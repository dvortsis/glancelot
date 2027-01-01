#version 440
layout(location=0) in vec2 texCoord;
layout(location=0) out vec4 fragColor;
// options: checkerboard, colour table, mode (Sampling in image_canvas.cpp). grid: the size of the level that is read, in
// texels, and one divided by it. extent: the part of it that the photo fills. sampling: texels of that level for one
// physical pixel, and the level of reducedImage (below 0: sourceImage).
layout(std140,binding=0) uniform Params { mat4 matrix; vec4 background; vec4 options; vec4 grid; vec4 extent; vec4 sampling; } params;
layout(binding=1) uniform sampler2D sourceImage;    // straight alpha, as decoded
layout(binding=2) uniform sampler2D outputColorLut;
layout(binding=3) uniform sampler2D reducedImage;   // half the size and smaller, premultiplied
vec3 outputColor(vec3 rgb) {
    vec3 p=clamp(rgb,0.0,1.0)*32.0;
    float b=floor(p.b);
    vec2 lo=vec2(b*33.0+p.r+0.5,p.g+0.5)/vec2(1089.0,33.0);
    vec2 hi=vec2(min(b+1.0,32.0)*33.0+p.r+0.5,p.g+0.5)/vec2(1089.0,33.0);
    return mix(texture(outputColorLut,lo).rgb,texture(outputColorLut,hi).rgb,p.b-b);
}
// One texel, premultiplied: a clear pixel has no colour to give to its neighbours. Outside the photo its edge goes on.
// Read with textureLod at the texel's centre, because the older GLSL versions that qsb also writes have no texelFetch.
vec4 texel(vec2 index) {
    vec2 at=(clamp(index,vec2(0.0),params.grid.xy-1.0)+0.5)*params.grid.zw;
    if (params.sampling.z>=0.0) return textureLod(reducedImage,at,params.sampling.z);
    vec4 straight=textureLod(sourceImage,at,0.0);
    return vec4(straight.rgb*straight.a,straight.a);
}
// Smaller than the photo: the mean of everything under the physical pixel, each texel by the area it has there.
// Eight texels each way are enough for seven to a pixel; the chain of levels keeps it far below that.
vec4 area(vec2 p) {
    vec2 from=max(p-params.sampling.xy*0.5,vec2(0.0));
    vec2 to=min(p+params.sampling.xy*0.5,params.extent.xy);
    vec2 first=floor(from);
    vec4 sum=vec4(0.0);
    float total=0.0;
    for (int y=0;y<8;++y) {
        float row=first.y+float(y);
        if (row>=to.y) break;
        float high=min(row+1.0,to.y)-max(row,from.y);
        for (int x=0;x<8;++x) {
            float column=first.x+float(x);
            if (column>=to.x) break;
            float weight=high*(min(column+1.0,to.x)-max(column,from.x));
            sum+=weight*texel(vec2(column,row));
            total+=weight;
        }
    }
    return sum/max(total,0.000001);
}
// Larger than the photo: bicubic (Catmull-Rom). It goes through every pixel's own value, so 1:1 stays as it is.
vec4 cubicWeights(float t) {
    float t2=t*t, t3=t2*t;
    return vec4(-0.5*t3+t2-0.5*t,1.5*t3-2.5*t2+1.0,-1.5*t3+2.0*t2+0.5*t,0.5*t3-0.5*t2);
}
vec4 cubic(vec2 p) {
    vec2 first=floor(p-0.5), t=p-0.5-first;
    vec4 across=cubicWeights(t.x), down=cubicWeights(t.y), sum=vec4(0.0);
    for (int y=0;y<4;++y) for (int x=0;x<4;++x)
        sum+=across[x]*down[y]*texel(first+vec2(float(x)-1.0,float(y)-1.0));
    sum.a=clamp(sum.a,0.0,1.0);
    sum.rgb=clamp(sum.rgb,vec3(0.0),vec3(sum.a));
    return sum;
}
// VIEW-05-07 experiment: what the canvas did before, and the graphics card's own mip filter.
vec4 linear(vec2 p) {
    vec2 first=floor(p-0.5), t=p-0.5-first;
    return mix(mix(texel(first),texel(first+vec2(1.0,0.0)),t.x),mix(texel(first+vec2(0.0,1.0)),texel(first+vec2(1.0,1.0)),t.x),t.y);
}
vec4 trilinear(vec2 p) {
    float level=max(log2(max(params.sampling.x,params.sampling.y))+params.sampling.w,0.0);
    vec2 at=p*0.5*params.extent.zw;
    if (level>=1.0) return textureLod(reducedImage,at,level-1.0);
    return mix(linear(p),textureLod(reducedImage,at,0.0),level);
}
void main() {
    float mode=params.options.z;
    if (mode>2.5 && mode<3.5) { // the first reduced level: every texel is the mean of four
        vec2 p=floor(gl_FragCoord.xy)*2.0;
        fragColor=0.25*(texel(p)+texel(p+vec2(1.0,0.0))+texel(p+vec2(0.0,1.0))+texel(p+vec2(1.0,1.0)));
        return;
    }
    vec2 p=texCoord*params.extent.xy;
    vec4 source;
    if (mode<0.5) source=texel(floor(p));
    else if (mode<1.5) source=area(p);
    else if (mode<2.5) source=cubic(p);
    else if (mode<4.5) source=linear(p);
    else source=trilinear(p);
    if (params.options.y>0.5 && source.a>0.0) source.rgb=outputColor(source.rgb/source.a)*source.a;
    vec3 backdrop=params.background.rgb;
    if (params.options.x>0.5) {
        float tile=mod(floor(gl_FragCoord.x/12.0)+floor(gl_FragCoord.y/12.0),2.0);
        backdrop=vec3(mix(0.25,0.38,tile));
    }
    fragColor=vec4(source.rgb+backdrop*(1.0-source.a),1.0);
}
