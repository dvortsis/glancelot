#include "glancelot/perf_trace.hpp"
#include "image_canvas.hpp"
#include "../app/key_rules.hpp"
#include "graphics_watch.hpp"
#include <QQuickWindow>
#include <QKeyEvent>
#include <QKeySequence>
#include <QFile>
#include <QMatrix4x4>
#include <QPointer>
#include <QTimer>
#include <QtMath>
#include <rhi/qshader.h>
#include <rhi/qrhi.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <utility>

namespace {
QShader shader(const char* path) {
    QFile file(QString::fromUtf8(path));
    return file.open(QIODevice::ReadOnly) ? QShader::fromSerialized(file.readAll()) : QShader{};
}
constexpr qint64 defaultTextureBudget = 256LL * 1024 * 1024;
// What image.frag does with the texels (options.z).
enum class Sampling { Point, Area, Cubic, Reduce };
constexpr int kAreaTexels = 7;        // the widest pixel that image.frag's area() covers, in texels of the level it reads
constexpr int kReducedStep = 16;      // the first reduced level is padded to a multiple of this, so that four halvings are exact
constexpr int kReducedLevels = 5;
// D3: one texture of the size before this one is kept, so that stepping between upright and wide photos makes none. It counts
// towards the canvas's own texture budget and goes as soon as a photo needs the room.
constexpr qint64 kSpareBytes = 64LL * 1024 * 1024;
#ifdef GLANCELOT_CANVAS_TESTING
#define GLANCELOT_CANVAS_COUNT(what) (++ImageCanvas::testCounts.what)
#else
#define GLANCELOT_CANVAS_COUNT(what) static_cast<void>(0)
#endif
// VIEW-05-07: the sizes of the chain that is kept beside a texture, from half of it downwards.
QSize reducedSize(QSize texels) {
    const auto half=[](int edge){return ((edge+1)/2+kReducedStep-1)/kReducedStep*kReducedStep;};
    return {half(texels.width()),half(texels.height())};
}
QSize levelSize(QSize first,int level) { return {std::max(1,first.width()>>level),std::max(1,first.height()>>level)}; }
qint64 chainBytes(QSize first) {
    qint64 bytes=0;
    for (int level=0;;++level) {
        const QSize size=levelSize(first,level);
        bytes+=qint64(size.width())*size.height()*4;
        if (size==QSize(1,1)) return bytes;
    }
}
}

class ImageRenderer final : public QQuickRhiItemRenderer {
    struct Params { // the uniform block of both shaders
        float matrix[16]{}, background[4]{0,0,0,1}, options[4]{}, grid[4]{1,1,1,1}, extent[4]{1,1,1,1}, sampling[4]{1,1,-1,0};
        void place(const QMatrix4x4& value) { std::memcpy(matrix,value.constData(),sizeof(matrix)); }
        // Reads a level of `size` texels of which the photo fills `filled`; `perPixel` of them make one physical pixel.
        void read(QSize size,QSizeF filled,QSizeF perPixel,int level) {
            grid[0]=float(size.width()); grid[1]=float(size.height()); grid[2]=1/grid[0]; grid[3]=1/grid[1];
            extent[0]=float(filled.width()); extent[1]=float(filled.height());
            sampling[0]=float(perPixel.width()); sampling[1]=float(perPixel.height()); sampling[2]=float(level);
        }
    };
    static_assert(sizeof(Params)==144);
    std::unique_ptr<QRhiBuffer> vertices, uniforms;
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiTexture> colorTexture;
    std::unique_ptr<QRhiSampler> colorSampler;
    std::unique_ptr<QRhiSampler> sampler;
    // D3: `bindings` and `pipeline` live as long as the renderer. A texture that is replaced sets `bindingsStale`, and the same
    // object is filled again. Its layout never changes, so the pipeline stays valid; only another kind of target needs a new one.
    std::unique_ptr<QRhiShaderResourceBindings> bindings;
    std::unique_ptr<QRhiGraphicsPipeline> pipeline;
    bool bindingsStale{true}, reduceBindingsStale{true};
    QVector<quint32> pipelineTarget;     // the target's format that `pipeline` was made for, and its samples
    int pipelineSamples{};
    std::unique_ptr<QRhiTexture> spare;  // holds nothing that may be shown: whoever takes it uploads first
    qint64 spareBytes{};
    // VIEW-05-07: the photo at half its size and smaller, for a view where more than kAreaTexels meet in a pixel. It is made on the
    // graphics card from `texture`, when such a view draws the photo a second time, and is only ever extra: without room for it
    // the photo is drawn from `texture` alone.
    std::unique_ptr<QRhiTexture> reduced;
    std::unique_ptr<QRhiTextureRenderTarget> reducedTarget;
    std::unique_ptr<QRhiRenderPassDescriptor> reducedPass;
    std::unique_ptr<QRhiShaderResourceBindings> reduceBindings;
    std::unique_ptr<QRhiGraphicsPipeline> reducePipeline;
    std::unique_ptr<QRhiBuffer> reduceUniforms;
    std::unique_ptr<QRhiSampler> reducedSampler;
    qint64 reducedBytes{};
    bool reducedStale{}, reducedRefused{}; // `texture` has newer pixels; the graphics card said no
    int reducedRetries{};
    QRhi* device{};
    // What is drawn. While a better tier of the same picture is there but the view has no use for its detail, the texture of
    // the lower one stays: nothing on screen changes when the full photo arrives, and nothing large is uploaded for it.
    glancelot::PhotoImage image;
    glancelot::PhotoImage better;        // set: `image` gave up its pixels and only its texture is left, unless the better tier can't be drawn
    QSize source;                        // the photo's size, which every position is in
    QImage colorLut;
    bool colorUpload{true};
    qint64 imageKey{};
    qint64 textureBudget{defaultTextureBudget},aggregateBudget{defaultTextureBudget};
    std::shared_ptr<CanvasTextureAdmission> admission;
    qint64 reservedBytes{};
    int retryCount{};
    bool upload{}, vertexUpload{}, nearest{}, checker{};
    QColor background;
    QSizeF viewport;
    qreal zoom{1}, dpr{1};
    QPointF pan;
    int rotation{};
    QPointer<ImageCanvas> owner;
    QString error;
    bool errorTold{};                    // the canvas knows `error`; a new renderer or photo says it again, also that there is none
    bool away{};                         // the photo may have stopped the graphics card (GraphicsCard): nothing of it is used
    bool canDraw(const glancelot::PhotoImage& photo) const {
        const int limit=rhi()->resourceLimit(QRhi::TextureSizeMax);
        return photo.pixels.format()==QImage::Format_RGBA8888 && photo.sizeInBytes()<=textureBudget
            && photo.pixels.width()<=limit && photo.pixels.height()<=limit;
    }
    void dropReduced() {
        if (reduced) bindingsStale=true;
        reduceBindingsStale=true; reducedTarget.reset(); reduced.reset();
        if (admission && reducedBytes) admission->release(reducedBytes);
        reducedBytes=0; reducedRefused=false; reducedRetries=0;
    }
    bool refuseForTest() const {
#ifdef GLANCELOT_CANVAS_TESTING
        return ImageCanvas::testRefuseTextures;
#else
        return false;
#endif
    }
    // Makes room for the smaller levels of `texture`. Its budget is the same one, and the photo itself always comes first.
    bool ensureReduced() {
        if (reduced) return true;
        if (reducedRefused || !admission) return false;
        const QSize size=reducedSize(texture->pixelSize());
        const qint64 bytes=chainBytes(size);
        if (reservedBytes+bytes>textureBudget) return false;
        if (reservedBytes+bytes+spareBytes>textureBudget) dropSpare();
        if (!reserveRoom(bytes)) { retryLater(reducedRetries); return false; }
        reducedBytes=bytes;
        GLANCELOT_CANVAS_COUNT(textures);
        reduced.reset(rhi()->newTexture(QRhiTexture::RGBA8,size,1,QRhiTexture::RenderTarget|QRhiTexture::MipMapped|QRhiTexture::UsedWithGenerateMips));
        bool made=!refuseForTest() && reduced->create();
        if (made) {
            reducedTarget.reset(rhi()->newTextureRenderTarget(QRhiTextureRenderTargetDescription(QRhiColorAttachment(reduced.get()))));
            if (!reducedPass) reducedPass.reset(reducedTarget->newCompatibleRenderPassDescriptor());
            reducedTarget->setRenderPassDescriptor(reducedPass.get());
            made=reducedTarget->create();
        }
        if (!made) { dropReduced(); reducedRefused=true; return false; }
        bindingsStale=true; reducedStale=true; reducedRetries=0;
        return true;
    }
    // Names the textures that are read now. Slot 2 is the output colour table (D4).
    bool bind(std::unique_ptr<QRhiShaderResourceBindings>& into,QRhiBuffer* values,QRhiTexture* smaller) {
        constexpr auto fragment=QRhiShaderResourceBinding::FragmentStage;
        if (!into) into.reset(rhi()->newShaderResourceBindings());
        // OpenGL keeps one sampler for each texture. The smaller levels' one would make the colour table read as black.
        auto* const levels=smaller==colorTexture.get() ? colorSampler.get() : reducedSampler.get();
        into->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0,QRhiShaderResourceBinding::VertexStage|fragment,values),
            QRhiShaderResourceBinding::sampledTexture(1,fragment,texture.get(),sampler.get()),
            QRhiShaderResourceBinding::sampledTexture(2,fragment,colorTexture.get(),colorSampler.get()),
            QRhiShaderResourceBinding::sampledTexture(3,fragment,smaller,levels)});
        return into->create();
    }
    std::unique_ptr<QRhiGraphicsPipeline> newPipeline(QRhiShaderResourceBindings* resources,QRhiRenderPassDescriptor* pass,int samples) {
        const auto vs=shader(":/shaders/src/render/image.vert.qsb");
        const auto fs=shader(":/shaders/src/render/image.frag.qsb");
        std::unique_ptr<QRhiGraphicsPipeline> made(rhi()->newGraphicsPipeline());
        GLANCELOT_CANVAS_COUNT(pipelines);
        made->setTopology(QRhiGraphicsPipeline::TriangleStrip);
        made->setShaderStages({{QRhiShaderStage::Vertex,vs},{QRhiShaderStage::Fragment,fs}});
        QRhiVertexInputLayout layout;
        layout.setBindings({{4*sizeof(float)}});
        layout.setAttributes({{0,0,QRhiVertexInputAttribute::Float2,0},{0,1,QRhiVertexInputAttribute::Float2,2*sizeof(float)}});
        made->setVertexInputLayout(layout);
        made->setShaderResourceBindings(resources);
        made->setSampleCount(samples);
        made->setRenderPassDescriptor(pass);
        if (!vs.isValid() || !fs.isValid() || !made->create()) made.reset();
        return made;
    }
    // Everything the pass that fills the first reduced level needs, apart from its target.
    bool prepareReduce() {
        if (!reduceUniforms) {
            reduceUniforms.reset(rhi()->newBuffer(QRhiBuffer::Dynamic,QRhiBuffer::UniformBuffer,sizeof(Params)));
            if (!reduceUniforms->create()) { reduceUniforms.reset(); return false; }
        }
        // The level that is written can't be read in the same pass, so the colour table stands in for it.
        if (reduceBindingsStale) reduceBindingsStale=!bind(reduceBindings,reduceUniforms.get(),colorTexture.get());
        if (!reduceBindingsStale && !reducePipeline) reducePipeline=newPipeline(reduceBindings.get(),reducedPass.get(),1);
        return !reduceBindingsStale && reducePipeline;
    }
    // Fills the smaller levels from `texture`. `updates` carries the photo's upload and is used up; the next one comes back.
    QRhiResourceUpdateBatch* reduce(QRhiCommandBuffer* cb,QRhiResourceUpdateBatch* updates) {
        Params values;
        QMatrix4x4 whole; whole.scale(2,2); // the quad is one unit wide, the target two
        values.place(whole);
        values.read(texture->pixelSize(),texture->pixelSize(),{2,2},-1);
        values.options[2]=float(Sampling::Reduce);
        updates->updateDynamicBuffer(reduceUniforms.get(),0,sizeof(values),&values);
        cb->beginPass(reducedTarget.get(),Qt::transparent,{1.0f,0},updates);
        cb->setGraphicsPipeline(reducePipeline.get());
        cb->setViewport({0,0,float(reduced->pixelSize().width()),float(reduced->pixelSize().height())});
        cb->setShaderResources(reduceBindings.get());
        const QRhiCommandBuffer::VertexInput input(vertices.get(),0);
        cb->setVertexInput(0,1,&input);
        cb->draw(4);
        cb->endPass();
        auto* next=rhi()->nextResourceUpdateBatch();
        next->generateMips(reduced.get());
        reducedStale=false;
        return next;
    }
    void dropSpare() {
        spare.reset(); if (admission && spareBytes) admission->release(spareBytes);
        spareBytes=0;
    }
    bool reserveRoom(qint64 bytes) { // the spare texture is the first to go
        if (!admission) return false;
        if (admission->reserve(bytes,aggregateBudget)) return true;
        if (!spareBytes) return false;
        dropSpare();
        return admission->reserve(bytes,aggregateBudget);
    }
    // Another photo comes, of another size. Its texture may be the spare one, and the one it replaces becomes the spare.
    void putTextureAside(QSize wanted,qint64 wantedBytes) {
        dropReduced();
        bindingsStale=true; imageKey=0;
        auto last=std::move(texture); const qint64 lastBytes=std::exchange(reservedBytes,0);
        if (spare && spare->pixelSize()==wanted) { texture=std::move(spare); reservedBytes=std::exchange(spareBytes,0); }
        dropSpare();
        if (last && lastBytes<=kSpareBytes && lastBytes+wantedBytes<=textureBudget) { spare=std::move(last); spareBytes=lastBytes; }
        else if (last) { last.reset(); if (admission && lastBytes) admission->release(lastBytes); }
    }
    bool newTexture(QSize size) {
        texture.reset(rhi()->newTexture(QRhiTexture::RGBA8,size));
        GLANCELOT_CANVAS_COUNT(textures);
        if (!texture->create()) texture.reset();
        return texture!=nullptr;
    }
    void releaseTexture() {
        dropReduced(); dropSpare(); bindingsStale=true;
        texture.reset();if(admission&&reservedBytes)admission->release(reservedBytes);reservedBytes=0;
    }
    // Puts a texture for the better tier in place of the one on screen. Without room for it, the one on screen stays.
    bool takeBetter() {
        if (!admission) return false;
        dropReduced(); dropSpare();                             // this view shows every pixel there is: it needs no smaller level
        const qint64 bytes=better.sizeInBytes(), before=reservedBytes;
        const auto admit=[&](qint64 wanted,qint64 instead) {   // together they may be too much, one after the other not
            if (admission->reserve(wanted,aggregateBudget)) { admission->release(instead); return true; }
            admission->release(instead);
            return admission->reserve(wanted,aggregateBudget);
        };
        std::unique_ptr<QRhiTexture> next;
        if (admit(bytes,before)) {
            next.reset(rhi()->newTexture(QRhiTexture::RGBA8,better.pixels.size()));
            GLANCELOT_CANVAS_COUNT(textures);
            if (!refuseForTest() && next->create()) {
                bindingsStale=true; texture=std::move(next); reservedBytes=bytes;
                image=better; better=glancelot::PhotoImage(); upload=true; retryCount=0;
                return true;
            }
            admission->release(bytes);
        }
        if (!admission->reserve(before,aggregateBudget)) { reservedBytes=0; texture.reset(); }   // someone else was faster
        return false;
    }
    void retryLater(int& tries) {
        const auto target=owner;
        const auto token=admission;
        if(target&&token&&tries++<10&&token->beginRetry())QMetaObject::invokeMethod(target,[target,token]{
            if(!target){token->endRetry();return;}
            // One bounded retry per admission owner. A blocked migration reports a recoverable
            // error instead of scheduling a permanent 60 Hz polling loop.
            QTimer::singleShot(100,target,[target,token]{token->endRetry();if(target)target->update();});
        },Qt::QueuedConnection);
    }
    // D4's place: the table that turns sRGB into the colours of the monitor. Another table is uploaded with the next frame, and
    // neither the photo's texture nor the pipeline changes. No table: a single white texel, which the shader doesn't read.
    void takeColour(const QImage& table) {
        if (colorLut.cacheKey()==table.cacheKey()) return;
        colorLut=table; colorUpload=true;
        const QSize required=colorLut.isNull()?QSize(1,1):colorLut.size();
        if (colorTexture && colorTexture->pixelSize()!=required) { bindingsStale=reduceBindingsStale=true; colorTexture.reset(); }
    }
    void fail(const QString& message) {
        if (errorTold && error == message) return;
        // Qt is about to replace this renderer, and the next one draws the photo. Nothing has to be done by the user.
        if (!message.isEmpty() && rhi()->isDeviceLost()) return;
        errorTold = true; error = message;
        const auto target=owner;
        if (target) QMetaObject::invokeMethod(target, [target,message] {
            if (target) target->reportRendererError(message);
        }, Qt::QueuedConnection);
    }
    void reset() {
        pipeline.reset(); bindings.reset(); releaseTexture(); reducePipeline.reset(); reduceBindings.reset(); reducedPass.reset(); reduceUniforms.reset(); reducedSampler.reset();
        sampler.reset(); colorTexture.reset(); colorSampler.reset(); colorUpload=true;
        uniforms.reset(); vertices.reset(); imageKey=0; vertexUpload=true; upload=true;
    }
public:
    ~ImageRenderer() override {releaseTexture();}
protected:
    void synchronize(QQuickRhiItem* base) override {
        auto* item=static_cast<ImageCanvas*>(base);
        if(admission && admission!=item->m_gpuAdmission)releaseTexture();
        admission=item->m_gpuAdmission;aggregateBudget=item->m_aggregateTextureBudget;
        owner=item;
        textureBudget=item->m_textureBudget;
        const auto& card=glancelot::render::GraphicsCard::card();
        const bool unheard=card.unheard();                      // nobody has decided yet, and what was drawn stays a suspect
        away=!item->m_photo.isNull() && (unheard || card.state(item->m_graphicsName)!=glancelot::render::PhotoState::Drawn);
        if (!unheard) item->m_drawnName=away || item->m_photo.isNull() ? QString() : item->m_graphicsName;
        if (!away) item->m_drawnIn=glancelot::render::GraphicsWatch::generation(item->window());
        if (reservedBytes+reducedBytes+spareBytes>textureBudget) dropSpare();
        const auto& next=item->m_photo;
        if (next.cacheKey()!=(better.isNull()?image:better).cacheKey()) {
            errorTold=false; // the canvas has dropped the message of the photo before
            if (better.isNull() && texture && !upload && next.refines(image)) {
                item->keepDrawable(canDraw(next)?glancelot::PhotoImage():image);
                better=next; image=glancelot::PhotoImage(); retryCount=0;
            } else { image=next; better=glancelot::PhotoImage(); upload=true; retryCount=0; }
        }
        // The whole photo is too large for the graphics card and the texture of the smaller decode is gone, after a loss or in a new
        // window: that decode is drawn again, and the whole photo waits behind it as before.
        if (!texture && !item->m_drawable.isNull() && next.refines(item->m_drawable) && !canDraw(next)) {
            better=next; image=item->m_drawable; upload=true;
        } else if (!item->m_drawable.isNull() && canDraw(next)) item->keepDrawable({}); // there is room now
        source=next.size();
        takeColour(item->m_outputColorLut);
        nearest=item->m_nearest;
        viewport=item->size(); zoom=item->m_zoom; pan=item->m_pan;
        rotation=item->m_rotation; dpr=item->dpr(); background=item->m_background;
        checker=item->m_checkerboard;
    }
    void initialize(QRhiCommandBuffer*) override {
        // Qt 6.8 calls this for every change, not only for a new target. What fits another target is found out in render().
        if (device != rhi()) { reset(); device=rhi(); }
    }
    void render(QRhiCommandBuffer* cb) override {
        // CPU command submission only: GPU completion/display presentation need platform qualification.
        glancelot::perf::ScopedSpan submission(glancelot::perf::Stage::Present,std::uint64_t(image.cacheKey()));
        QRhiResourceUpdateBatch* updates=rhi()->nextResourceUpdateBatch();
        if (!better.isNull() && !away) {
            // The view shows more pixels than the texture has, or the texture is gone: take the better tier, if it can be drawn.
            const bool wanted=!texture || zoom*source.width()>texture->pixelSize().width()+.5 || zoom*source.height()>texture->pixelSize().height()+.5;
            if (texture && wanted && canDraw(better) && !takeBetter()) retryLater(retryCount);
            if (!better.isNull() && !texture && image.isNull()) { image=better; better=glancelot::PhotoImage(); upload=true; retryCount=0; }
        }
        const bool keepsTexture=!better.isNull() && image.isNull();
        bool drawable=!away && (keepsTexture || !image.isNull());
        if (away) fail({});
        if (drawable && !keepsTexture && !canDraw(image)) {
            fail(QStringLiteral("Image exceeds this canvas's GPU limits or has an unsupported pixel format."));
            drawable=false;
        }
        if (!drawable) {
            // Do not retain a previous selection's VRAM when the selection is empty or rejected.
            releaseTexture(); imageKey=0; upload=true;
        }
        if (drawable && !keepsTexture && (!texture || texture->pixelSize()!=image.pixels.size())) {
            const QSize size=image.pixels.size(); const qint64 bytes=image.sizeInBytes();
            putTextureAside(size,bytes);
            // Admission precedes allocation; at most one 256 MiB texture and its upload staging.
            if (texture) retryCount=0;
            else if(!reserveRoom(bytes)) {
                drawable=false;
                if(retryCount==10)fail(QStringLiteral("Waiting for the previous window to release image textures. Resize or recover the pane to retry."));
                retryLater(retryCount);
            } else {
                retryCount=0;reservedBytes=bytes;
                bool made=newTexture(size);
                if (!made && spare) { dropSpare(); made=newTexture(size); }
                if (!made) { releaseTexture(); drawable=false; fail(QStringLiteral("GPU texture allocation failed.")); }
            }
            upload=true;
        }
        if (drawable && !vertices) {
            vertices.reset(rhi()->newBuffer(QRhiBuffer::Immutable,QRhiBuffer::VertexBuffer,16*sizeof(float)));
            uniforms.reset(rhi()->newBuffer(QRhiBuffer::Dynamic,QRhiBuffer::UniformBuffer,sizeof(Params)));
            if (!vertices->create() || !uniforms->create()) {
                vertices.reset(); uniforms.reset(); drawable=false; fail(QStringLiteral("GPU buffer allocation failed."));
            }
            vertexUpload=true;
        }
        if (drawable && !sampler) {
            // The shader reads whole texels and weighs them itself.
            sampler.reset(rhi()->newSampler(QRhiSampler::Nearest,QRhiSampler::Nearest,QRhiSampler::None,QRhiSampler::ClampToEdge,QRhiSampler::ClampToEdge));
            reducedSampler.reset(rhi()->newSampler(QRhiSampler::Nearest,QRhiSampler::Nearest,QRhiSampler::Nearest,QRhiSampler::ClampToEdge,QRhiSampler::ClampToEdge));
            if (!sampler->create() || !reducedSampler->create()) { sampler.reset(); reducedSampler.reset(); drawable=false; fail(QStringLiteral("GPU sampler creation failed.")); }
        }
        if (drawable && !colorTexture) {
            colorTexture.reset(rhi()->newTexture(QRhiTexture::RGBA8, colorLut.isNull() ? QSize(1,1) : colorLut.size()));
            GLANCELOT_CANVAS_COUNT(textures); bindingsStale=reduceBindingsStale=true;
            if (!colorTexture->create()) { colorTexture.reset(); drawable=false; fail(QStringLiteral("Output color lookup allocation failed.")); }
            colorUpload=true;
        }
        if (drawable && !colorSampler) {
            colorSampler.reset(rhi()->newSampler(QRhiSampler::Linear,QRhiSampler::Linear,QRhiSampler::None,QRhiSampler::ClampToEdge,QRhiSampler::ClampToEdge));
            if (!colorSampler->create()) { colorSampler.reset(); drawable=false; fail(QStringLiteral("Output color sampler creation failed.")); }
        }
        if (drawable && colorUpload) {
            QImage identity(1,1,QImage::Format_RGBA8888); identity.fill(Qt::white);
            updates->uploadTexture(colorTexture.get(), colorLut.isNull() ? identity : colorLut); colorUpload=false;
        }
        // Texels of the texture for one physical pixel, from the texture itself: any tier can meet any size of view.
        QSizeF perPixel;
        int level=-1; // of `reduced`; -1 reads `texture`
        if (drawable) {
            perPixel={texture->pixelSize().width()/(source.width()*zoom),texture->pixelSize().height()/(source.height()*zoom)};
            const qreal most=std::max(perPixel.width(),perPixel.height());
            // Up to kAreaTexels the photo itself gives the best picture. Above that the first frame does without the smaller levels,
            // so that stepping through photos never waits for them, and asks for a second one. That reads the level with two to
            // four texels for a pixel.
            const bool first=!keepsTexture && (upload || imageKey!=image.cacheKey());
            if (most>kAreaTexels+.01) {
                if (first) update();
                else if (ensureReduced() && (!reducedStale || prepareReduce())) level=std::clamp(int(std::floor(std::log2(most/2)))-1,0,kReducedLevels-1);
            }
        }
        if (drawable && bindingsStale) {
            bindingsStale=!bind(bindings,uniforms.get(),reduced?reduced.get():colorTexture.get());
            if (bindingsStale) { drawable=false; fail(QStringLiteral("GPU resource binding failed.")); }
        }
        auto* const pass=renderTarget()->renderPassDescriptor();
        if (pipeline && (pipelineSamples!=renderTarget()->sampleCount() || pipelineTarget!=pass->serializedFormat())) pipeline.reset();
        if (drawable && !pipeline) {
            pipelineSamples=renderTarget()->sampleCount(); pipelineTarget=pass->serializedFormat();
            pipeline=newPipeline(bindings.get(),pass,pipelineSamples);
            if (!pipeline) { drawable=false; fail(QStringLiteral("GPU shader pipeline unavailable. Check the graphics driver and shader resources.")); }
        }
        if (drawable) {
            if (vertexUpload) {
                constexpr float data[]={-.5f,-.5f,0,0, .5f,-.5f,1,0, -.5f,.5f,0,1, .5f,.5f,1,1};
                updates->uploadStaticBuffer(vertices.get(),data); vertexUpload=false;
            }
            if (!keepsTexture && (upload || imageKey!=image.cacheKey())) {
                glancelot::perf::ScopedSpan uploadTiming(glancelot::perf::Stage::Upload,std::uint64_t(image.cacheKey()));
                uploadTiming.setBytes(std::uint64_t(image.sizeInBytes()));
                updates->uploadTexture(texture.get(),image.pixels); GLANCELOT_CANVAS_COUNT(uploads);
                upload=false; imageKey=image.cacheKey(); reducedStale=true;
            }
            // Project in actual target pixels: fractional OS scale must not turn a
            // nominal 1:1 image into a fractional-size texture quad.
            const auto target=renderTarget()->pixelSize();
            QMatrix4x4 projection;
            projection.ortho(0,float(target.width()),float(target.height()),0,-1,1);
            qreal cx=target.width()/2.0+pan.x()*dpr;
            qreal cy=target.height()/2.0+pan.y()*dpr;
            const bool all=texture->pixelSize()==source, actual=all && std::abs(zoom-1.0)<1e-8;
            // Whole pixels are the photo's own. Those of a smaller decode would only look like them, so that one stays smooth.
            const bool whole=nearest && all && zoom>1;
            if (whole || std::abs(zoom-1.0)<1e-8) {
                const qreal iw=rotation%180?source.height():source.width();
                const qreal ih=rotation%180?source.width():source.height();
                // Pixel-align odd-size images too; linear sampling at half-pixel
                // edges would blur an otherwise correctly scaled inspection view.
                cx=std::round(cx-iw/2)+iw/2;
                cy=std::round(cy-ih/2)+ih/2;
            }
            QMatrix4x4 model;
            model.translate(float(cx),float(cy));
            model.rotate(float(rotation),0,0,1);
            model.scale(float(source.width()*zoom),float(source.height()*zoom));
            const auto matrix=rhi()->clipSpaceCorrMatrix()*projection*model;
            Params values;
            values.place(matrix);
            values.background[0]=float(background.redF()); values.background[1]=float(background.greenF());
            values.background[2]=float(background.blueF());
            values.options[0]=checker?1.f:0.f;
            values.options[1]=colorLut.isNull()?0.f:1.f;
            const auto how=actual || whole ? Sampling::Point : std::max(perPixel.width(),perPixel.height())<=1 ? Sampling::Cubic : Sampling::Area;
            const QSizeF texels=texture->pixelSize();
            if (level>=0) {
                const qreal part=1.0/(2<<level);
                values.read(levelSize(reduced->pixelSize(),level),texels*part,perPixel*part,level);
            } else values.read(texture->pixelSize(),texels,perPixel,-1);
            if (how==Sampling::Area) for (int axis=0;axis<2;++axis) values.sampling[axis]=std::min(values.sampling[axis],float(kAreaTexels));
            values.options[2]=float(how);
            updates->updateDynamicBuffer(uniforms.get(),0,sizeof(values),&values);
            if (level>=0 && reducedStale) updates=reduce(cb,updates);
            fail({});
        }
        GLANCELOT_CANVAS_COUNT(draws);
        cb->beginPass(renderTarget(),background,{1.0f,0},updates);
        if (drawable) {
            cb->setGraphicsPipeline(pipeline.get());
            cb->setViewport({0,0,float(renderTarget()->pixelSize().width()),float(renderTarget()->pixelSize().height())});
            cb->setShaderResources(bindings.get());
            const QRhiCommandBuffer::VertexInput input(vertices.get(),0);
            cb->setVertexInput(0,1,&input);
            cb->draw(4);
        }
        cb->endPass();
    }
};

ImageCanvas::~ImageCanvas() {
    s_canvases.removeOne(this);
    unwatchHold();
    // A canvas destroyed before its window (for example inside a Loader) gives the window back its persistent scene graph.
    if (m_visibilityWindow) m_visibilityWindow->setPersistentSceneGraph(true);
}
ImageCanvas::ImageCanvas(QQuickItem* parent):QQuickRhiItem(parent) {
    setAlphaBlending(false);
    // Release an old hidden window's scene graph instead of waiting for it to render
    // again after a pane migration. Admission remains shared until retirement.
    connect(this,&QQuickItem::windowChanged,this,[this,previous=QPointer<QQuickWindow>{}](QQuickWindow* current) mutable {
        if(previous&&previous!=current&&!previous->isExposed())previous->releaseResources();
        previous=current;
        watchVisibility(current);
        glancelot::render::GraphicsWatch::follow(current);
    });
    connect(this,&QQuickRhiItem::effectiveColorBufferSizeChanged,this,[this] { refreshFit(); });
    connect(this,&ImageCanvas::viewChanged,this,&ImageCanvas::askForDetail);
    s_canvases.append(this);
    glancelot::render::GraphicsCard::photos=&ImageCanvas::photosInView;
    glancelot::render::GraphicsCard::changed=[] { for (auto* canvas : QList<ImageCanvas*>(s_canvases)) canvas->followGraphics(); };
    glancelot::render::GraphicsWatch::follow(window()); // a canvas that is made inside a window was told before it could listen
}
void ImageCanvas::setReleaseWhenHidden(bool value) {
    if (m_releaseWhenHidden==value) return;
    m_releaseWhenHidden=value;
    // QML may assign the property before or after the item joins its window.
    watchVisibility(window());
    emit releaseWhenHiddenChanged();
}
// A persistent scene graph (Qt's default) survives hide() and releaseResources(): the threaded render loop logs
// "persistent SG, avoiding cleanup" and the renderer keeps its QImage copy, texture and admission reservation. With a
// non-persistent scene graph, hiding wipes it; the renderer is destroyed on the render thread and releaseTexture() runs.
// The graphics device stays persistent, so showing the window again only rebuilds the scene graph.
void ImageCanvas::watchVisibility(QQuickWindow* current) {
    if (m_visibilityWindow && (m_visibilityWindow!=current || !m_releaseWhenHidden)) {
        disconnect(m_visibilityConnection);
        m_visibilityWindow->setPersistentSceneGraph(true);
        m_visibilityWindow=nullptr;
    }
    if (!m_releaseWhenHidden || !current || m_visibilityWindow==current) return;
    m_visibilityWindow=current;
    current->setPersistentSceneGraph(false);
    m_visibilityConnection=connect(current,&QWindow::visibleChanged,this,[window=QPointer<QQuickWindow>(current)](bool visible) {
        // hide() already requests the release on the threaded loop; repeating it is harmless and covers other loops'
        // cached resources.
        if (!visible && window) window->releaseResources();
    });
}
qint64 ImageCanvas::releaseHiddenTextures() {
    auto* const at=window();
    const qint64 before=admittedTextureBytes();
    if (!at || before==0 || (at->isExposed() && !(at->windowStates() & Qt::WindowMinimized))) return 0;
    // Only a scene graph that isn't persistent is taken down (see watchVisibility). The render thread has done so when this returns.
    const bool persistent=at->isPersistentSceneGraph();
    at->setPersistentSceneGraph(false); at->releaseResources(); at->setPersistentSceneGraph(persistent);
    return before-admittedTextureBytes();
}
QQuickRhiItemRenderer* ImageCanvas::createRenderer() { return new ImageRenderer; }
qreal ImageCanvas::dpr() const { return window()?window()->effectiveDevicePixelRatio():1; }
void ImageCanvas::setImageValue(const QVariant& value) {
    if (value.metaType()==QMetaType::fromType<glancelot::PhotoImage>()) setPhoto(value.value<glancelot::PhotoImage>());
    else setPhoto(value.value<QImage>());
}
QVariant ImageCanvas::frameOf(const QVariant& photo,const QVariant& frame) {
    glancelot::PhotoImage shown(frame.value<QImage>());
    const auto of=photo.value<glancelot::PhotoImage>();
    shown.identity=of.identity; shown.sourceToken=of.sourceToken;
    return QVariant::fromValue(shown);
}
void ImageCanvas::keepDrawable(const glancelot::PhotoImage& photo) {
    m_drawable={}; m_drawableBytes.release();
    if (photo.isNull()) return;
    const auto key=quint64(photo.cacheKey());
    auto bytes=glancelot::resource::ResourceLedger::instance().tryReserve({glancelot::resource::Ledger::CpuPixels,
        glancelot::resource::Priority::Visible,m_gpuAdmission->ledgerOwner(),photo.sizeInBytes(),key,0,"canvas-drawable"});
    if (!bytes) return;
    bytes.commit(photo.sizeInBytes(),key);
    m_drawableBytes=std::move(bytes); m_drawable=photo; m_drawable.moreDetail=nullptr;
}
QStringList ImageCanvas::photosInView(bool drawn) {
    QStringList names;
    for (const bool active : {true,false}) for (const auto* canvas : s_canvases) {
        const auto* window=canvas->window();
        const auto name=drawn ? canvas->m_drawnName : canvas->m_photo.isNull() ? QString() : canvas->m_graphicsName;
        if (!name.isEmpty() && !names.contains(name) && canvas->isVisible() && window && window->isExposed() && (QGuiApplication::focusWindow()==window)==active) names.append(name);
    }
    return names;
}
using glancelot::render::PhotoState;
bool ImageCanvas::photoLeftOut() const { return m_photoState==PhotoState::LeftOut; }
bool ImageCanvas::photoHeldBack() const { return m_photoState==PhotoState::HeldBack || m_photoState==PhotoState::Waits; }
bool ImageCanvas::photoWaiting() const { return m_photoState==PhotoState::Waits; }
void ImageCanvas::followGraphics() {
    const auto now=m_photo.isNull() ? PhotoState::Drawn : glancelot::render::GraphicsCard::card().state(m_graphicsName);
    const auto name=now==PhotoState::LeftOut ? m_graphicsName : QString();
    const bool news=std::exchange(m_leftOutName,name)!=name && !name.isEmpty(); // also one left-out photo after another
    update();
    if (now!=m_photoState) { m_photoState=now; emit photoStateChanged(); }
    // Later: the output gets a photo before the main window does.
    if (news && m_silent) QMetaObject::invokeMethod(this,&ImageCanvas::tellOthers,Qt::QueuedConnection);
}
void ImageCanvas::tellOthers() {
    if (!photoLeftOut()) return;
    const QList<ImageCanvas*> all=s_canvases;
    for (const auto* canvas : all) if (!canvas->m_silent && canvas->isVisible() && canvas->m_graphicsName==m_graphicsName) return; // it says so itself
    for (auto* canvas : all) if (!canvas->m_silent) emit canvas->silentPhotoLeftOut();
}
void ImageCanvas::tryPhotoAgain() { glancelot::render::GraphicsCard::card().tryPhoto(m_graphicsName); }
bool ImageCanvas::windowIsBlind(QQuickWindow* window) { const auto* watch=glancelot::render::GraphicsWatch::of(window); return watch && watch->blind(); }
void ImageCanvas::closingStops(QQuickWindow* window,const QString& sentence,bool show) { if (auto* watch=glancelot::render::GraphicsWatch::of(window)) watch->closingStops(sentence,show); }
GraphicsMotion* ImageCanvas::qmlAttachedProperties(QObject* object) { return new GraphicsMotion(object); }
static QList<GraphicsMotion*> motions;
GraphicsMotion::GraphicsMotion(QObject* parent):QObject(parent) {
    motions.append(this);
    glancelot::render::GraphicsCard::careful=[] { for (auto* motion : QList<GraphicsMotion*>(motions)) emit motion->carefulChanged(); };
}
GraphicsMotion::~GraphicsMotion() { motions.removeOne(this); }
bool GraphicsMotion::careful() const { return glancelot::render::GraphicsCard::lossSeen(); }
void ImageCanvas::askForDetail() {
    const auto ask=m_photo.moreDetail; // a copy: the answer may be another photo
    if (ask && m_zoom*sourceSize().width()>m_photo.pixels.width()+.5) ask();
}
void ImageCanvas::setPhoto(const glancelot::PhotoImage& value) {
    if (value.cacheKey()==m_photo.cacheKey()) return;
    // The next picture of an animation that can't be shown: the same message would come back at once.
    const bool frame=!value.isNull() && value.revision==0;
    if (value.samePhoto(m_photo)) {
        // The card was lost and the next renderer has not been here yet. If this one is too large, it draws the smaller pixels again.
        const bool fresh=m_photoState!=PhotoState::Drawn || (m_drawnIn && m_drawnIn!=glancelot::render::GraphicsWatch::generation(window()));
        if (m_drawable.isNull() && fresh && value.refines(m_photo)) keepDrawable(m_photo);
        if (frame) keepDrawable({}); else reportRendererError({});
        m_photo=value;
        emit imageChanged(); update();
        return;
    }
    // F037 zoom lock: a manually zoomed view keeps its magnification on the next photo (centred, upright).
    const bool keepZoom=m_zoomLock && !m_photo.isNull() && !value.isNull() && m_fitMode.isEmpty() && !m_loupe;
    const qreal lockedZoom=m_zoom;
    keepDrawable({});
    if (!value.sourceToken.isEmpty()) m_graphicsName=value.sourceToken;
    else if (value.identity!=0) m_graphicsName=QStringLiteral("photo %1").arg(value.identity);
    else if (m_graphicsName.isEmpty()) m_graphicsName=QStringLiteral("canvas %1").arg(quintptr(this));
    endLoupe(); m_photo=value; m_rotation=0; m_pan={}; m_fitMode="shrink";
    if (!frame) reportRendererError({});
    followGraphics(); refreshFit();
    if (keepZoom) { m_zoom=lockedZoom; m_fitMode.clear(); emit viewChanged(); }
    emit imageChanged(); update();
}
void ImageCanvas::setZoomLock(bool value) { if (m_zoomLock==value) return; m_zoomLock=value; emit zoomLockChanged(); }
// Preset magnification about the view centre; 1 is physical 1:1.
void ImageCanvas::zoomTo(qreal scale) {
    if (m_photo.isNull() || !std::isfinite(scale) || scale<=0) return;
    endLoupe(); zoomAt(scale/m_zoom,width()/2,height()/2);
}
// The part of the image the view shows, in source pixels (unrotated image space), clamped to the image.
QRectF ImageCanvas::visibleImageRect() const {
    if (m_photo.isNull()) return {};
    const QPointF a=imagePointAt(0,0), b=imagePointAt(width(),0), c=imagePointAt(0,height()), d=imagePointAt(width(),height());
    const qreal left=std::min({a.x(),b.x(),c.x(),d.x()}), right=std::max({a.x(),b.x(),c.x(),d.x()});
    const qreal top=std::min({a.y(),b.y(),c.y(),d.y()}), bottom=std::max({a.y(),b.y(),c.y(),d.y()});
    return QRectF(QPointF(left,top),QPointF(right,bottom)).intersected(QRectF(QPointF(0,0),QSizeF(sourceSize())));
}
// Navigator: puts source point (x, y) at the view centre.
void ImageCanvas::centerOn(qreal x,qreal y) {
    if (m_photo.isNull() || !std::isfinite(x) || !std::isfinite(y)) return;
    endLoupe();
    const qreal radians=qDegreesToRadians(qreal(m_rotation));
    const qreal dx=x-sourceSize().width()/2.0, dy=y-sourceSize().height()/2.0;
    const qreal px=std::cos(radians)*dx-std::sin(radians)*dy, py=std::sin(radians)*dx+std::cos(radians)*dy;
    m_pan=QPointF(-px,-py)*(m_zoom/dpr()); m_fitMode.clear(); emit viewChanged(); update();
}
void ImageCanvas::setTextureBudget(qint64 bytes) {
    bytes=std::max<qint64>(0,bytes);
    if (bytes==m_textureBudget) return;
    m_textureBudget=bytes; update();
}
void ImageCanvas::reportRendererError(const QString& value) {
    if (m_rendererError==value) return;
    m_rendererError=value; emit rendererErrorChanged();
}
void ImageCanvas::setBackground(QColor value) {
    if (!value.isValid() || value==m_background) return;
    m_background=value; emit appearanceChanged(); update();
}
void ImageCanvas::setCheckerboard(bool value) {
    if (m_checkerboard==value) return;
    m_checkerboard=value; emit appearanceChanged(); update();
}
void ImageCanvas::setBackdrop(const QString& value) {
    const bool checker=value==QLatin1String("checker");
    // The checkerboard lies behind the photo only. Around the photo it's white, as when one steps to it from white.
    const QColor color=checker?QColor(Qt::white):QColor::fromString(value);
    if (!color.isValid() || (checker==m_checkerboard && color==m_background)) return;
    m_checkerboard=checker; m_background=color; emit appearanceChanged(); update();
}
void ImageCanvas::setNearest(bool value) {
    if (m_nearest==value) return;
    m_nearest=value; emit appearanceChanged(); update();
}
void ImageCanvas::refreshFit() {
    const qreal currentDpr=dpr();
    if (m_fitMode.isEmpty() && currentDpr>0) m_pan*=m_lastDpr/currentDpr;
    m_lastDpr=currentDpr;
    if (!m_photo.isNull() && !m_fitMode.isEmpty() && width()>0 && height()>0) {
        const bool quarter=m_rotation%180!=0;
        const qreal iw=quarter?sourceSize().height():sourceSize().width();
        const qreal ih=quarter?sourceSize().width():sourceSize().height();
        const qreal x=width()*dpr()/iw, y=height()*dpr()/ih;
        if (m_fitMode=="actual") m_zoom=1;
        else if (m_fitMode=="width") m_zoom=x;
        else if (m_fitMode=="height") m_zoom=y;
        else if (m_fitMode=="fill") m_zoom=std::max(x,y);
        else m_zoom=m_fitMode=="fit"?std::min(x,y):std::min({x,y,qreal(1)});
        m_pan={};
    }
    emit viewChanged(); update();
}
void ImageCanvas::fit(const QString& mode) {
    endLoupe();
    if (mode!="shrink" && mode!="fit" && mode!="fill" && mode!="width" && mode!="height") return;
    m_fitMode=mode; refreshFit();
}
void ImageCanvas::actualSize() { endLoupe(); m_fitMode="actual"; refreshFit(); }
void ImageCanvas::zoomAt(qreal factor,qreal x,qreal y) {
    if (m_photo.isNull() || !std::isfinite(factor) || factor<=0 || !std::isfinite(x) || !std::isfinite(y)) return;
    const qreal target=std::clamp(m_zoom*factor,qreal(.001),qreal(64));
    const qreal ratio=target/m_zoom;
    const QPointF anchor(x-width()/2,y-height()/2);
    m_pan=anchor-(anchor-m_pan)*ratio;
    m_zoom=target; m_fitMode.clear(); emit viewChanged(); update();
}
QPointF ImageCanvas::imagePointAt(qreal x,qreal y) const {
    if (m_photo.isNull()) return {};
    const QPointF p=(QPointF(x-width()/2,y-height()/2)-m_pan)*(dpr()/m_zoom);
    const qreal radians=qDegreesToRadians(qreal(m_rotation));
    return {std::cos(radians)*p.x()+std::sin(radians)*p.y()+sourceSize().width()/2.0,
            -std::sin(radians)*p.x()+std::cos(radians)*p.y()+sourceSize().height()/2.0};
}
void ImageCanvas::panBy(qreal dx,qreal dy) {
    if (m_photo.isNull() || !std::isfinite(dx) || !std::isfinite(dy)) return;
    m_pan+=QPointF(dx,dy); m_fitMode.clear(); emit viewChanged(); update();
}
QPointF ImageCanvas::panLimit() const {
    if (m_photo.isNull()) return {};
    const QSizeF shown=QSizeF(m_rotation%180!=0?sourceSize().transposed():sourceSize())*(m_zoom/dpr());
    const auto beyond=[](qreal photo,qreal view) { return photo-view<1?qreal(0):(photo-view)/2; }; // less than a pixel is rounding
    return {beyond(shown.width(),width()),beyond(shown.height(),height())};
}
QPointF ImageCanvas::panWithin(qreal dx,qreal dy) const {
    if (m_photo.isNull() || !std::isfinite(dx) || !std::isfinite(dy)) return {};
    const QPointF limit=panLimit();
    const auto part=[](qreal at,qreal by,qreal limit) { return by>0?std::clamp(limit-at,qreal(0),by):std::clamp(-limit-at,by,qreal(0)); };
    return {part(m_pan.x(),dx,limit.x()),part(m_pan.y(),dy,limit.y())};
}
QVariantMap ImageCanvas::viewState() const {
    const auto center=imagePointAt(width()/2, height()/2);
    return {{"fit",m_fitMode},{"zoom",m_zoom},{"centerX",center.x()},{"centerY",center.y()},{"sourceWidth",sourceSize().width()},{"sourceHeight",sourceSize().height()},{"rotation",m_rotation}};
}
void ImageCanvas::setViewState(const QVariantMap& state) {
    if(state.contains("rotation")) {
        bool ok=false;const auto rotation=state.value("rotation").toInt(&ok);
        if(!ok||rotation<0||rotation>270||rotation%90)return;

    }
    const auto rotation=state.value("rotation",m_rotation).toInt();
    const auto mode=state.value("fit").toString();
    if(!mode.isEmpty()&&!QStringList{"actual","shrink","fit","fill","width","height"}.contains(mode))return;
    if (mode=="actual") { m_rotation=rotation;actualSize(); return; }
    if (!mode.isEmpty()) { m_rotation=rotation;fit(mode); return; }
    bool okZ=false,okX=false,okY=false;
    const qreal z=state.value("zoom").toDouble(&okZ);
    qreal x=state.value("centerX").toDouble(&okX), y=state.value("centerY").toDouble(&okY);
    const int sourceWidth=state.value("sourceWidth").toInt(),sourceHeight=state.value("sourceHeight").toInt();
    if(sourceWidth>0 && sourceHeight>0 && !m_photo.isNull()) { x*=qreal(sourceSize().width())/sourceWidth; y*=qreal(sourceSize().height())/sourceHeight; }
    if (!okZ || !okX || !okY || !std::isfinite(z) || z<.001 || z>64 || !std::isfinite(x) || !std::isfinite(y) || std::abs(x)>1e9 || std::abs(y)>1e9) return;
    m_rotation=rotation;endLoupe(); m_zoom=z; m_fitMode.clear(); m_lastDpr=dpr();
    const QPointF centered(x-sourceSize().width()/2.0,y-sourceSize().height()/2.0);
    const qreal radians=qDegreesToRadians(qreal(m_rotation));
    m_pan=-QPointF(std::cos(radians)*centered.x()-std::sin(radians)*centered.y(),std::sin(radians)*centered.x()+std::cos(radians)*centered.y())*(z/dpr());
    emit viewChanged(); update();
}
void ImageCanvas::setOutputColorLut(const QImage& atlas) {
    if (!atlas.isNull() && (atlas.size()!=QSize(1089,33) || atlas.format()!=QImage::Format_RGBA8888)) return;
    if (atlas.cacheKey()==m_outputColorLut.cacheKey()) return;
    m_outputColorLut=atlas; update();
}
void ImageCanvas::rotateClockwise() {
    endLoupe(); m_rotation=(m_rotation+90)%360;
    if (!m_fitMode.isEmpty()) refreshFit(); else { emit viewChanged(); update(); }
}
void ImageCanvas::beginLoupe(qreal x,qreal y) {
    if (m_loupe || m_photo.isNull()) return;
    m_savedZoom=m_zoom; m_savedPan=m_pan; m_savedFit=m_fitMode; m_loupe=true;
    zoomAt(std::max(qreal(1),m_zoom)/m_zoom,x,y);
    emit loupeChanged();
}
void ImageCanvas::endLoupe() {
    if (!m_loupe) return;
    m_zoom=m_savedZoom; m_pan=m_savedPan; m_fitMode=m_savedFit; m_loupe=false;
    unwatchHold();
    emit viewChanged(); emit loupeChanged(); update();
}
// INPUT-02 hold: exactly 1:1 around (x,y) until the key is released. The window filter sees the release wherever focus sits
// (a shortcut consumes the press, never the release); a deactivated window restores too. Auto-repeat releases are ignored.
void ImageCanvas::beginHold(qreal x,qreal y,const QString& sequence) {
    if (m_loupe || m_photo.isNull()) return;
    const auto parsed=QKeySequence::fromString(sequence,QKeySequence::PortableText);
    m_savedZoom=m_zoom; m_savedPan=m_pan; m_savedFit=m_fitMode; m_loupe=true;
    zoomAt(1/m_zoom,x,y);
    if (parsed.count()==1 && window()) {
        m_holdKey=int(parsed[0].key()); m_holdScanCode=glancelot::keys::pressedScanCode;
        m_holdWindow=window();
        m_holdWindow->installEventFilter(this);
    }
    emit loupeChanged();
}
void ImageCanvas::unwatchHold() {
    if (m_holdWindow) m_holdWindow->removeEventFilter(this);
    m_holdWindow=nullptr; m_holdKey=0; m_holdScanCode=0;
}
bool ImageCanvas::eventFilter(QObject* watched,QEvent* event) {
    if (m_loupe && watched==m_holdWindow) {
        const auto type=event->type();
        if (type==QEvent::KeyRelease || type==QEvent::KeyPress || type==QEvent::ShortcutOverride) {
            auto* key=static_cast<QKeyEvent*>(event);
            // The same physical key, because its code can differ by now (key_rules.hpp); by the code where there is no scan code.
            const bool same=m_holdKey!=0 && (m_holdScanCode && key->nativeScanCode() ? key->nativeScanCode()==m_holdScanCode : key->key()==m_holdKey);
            // The held key runs nothing else. When Shift goes up first, Windows repeats the "!" as a "1", which Qt sends as a new press.
            if (same && type!=QEvent::KeyRelease) { key->accept(); return true; }
            if (same && !key->isAutoRepeat()) endLoupe();
        } else if (type==QEvent::WindowDeactivate) endLoupe();
    }
    return false;
}
void ImageCanvas::cycleBackground() {
    static const QStringList presets{"#191919","#000000","#808080","#ffffff","checker"};
    const QString next=presets[(presets.indexOf(backdrop())+1)%presets.size()];
    setBackdrop(next);
    emit backdropPicked(next);
}
void ImageCanvas::geometryChange(const QRectF& now,const QRectF& old) {
    QQuickRhiItem::geometryChange(now,old); m_resizing=true; refreshFit(); m_resizing=false;
}



