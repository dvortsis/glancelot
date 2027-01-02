#pragma once
// D1A tests: how far are two pictures of one photo apart, and in what? Position, colour of flat areas and edges are measured
// apart, because only the last may differ between a scaled and a full decode.
#include <QImage>
#include <QRect>
#include <QTransform>
#include <algorithm>
#include <cmath>

namespace picture {
// Six flat areas of different colours, so a mirror or a turn shows. Their borders lean a little: along a border every offset to
// the pixel grid occurs, and its mean position is exact to a small part of a pixel.
constexpr double kLean = 0.02;
inline QColor area(int column,int row) {
    static const QColor colours[2][3]={{QColor(220,40,30),QColor(30,200,60),QColor(40,90,220)},{QColor(230,210,40),QColor(128,128,128),QColor(200,60,190)}};
    return colours[row][column];
}
inline QImage photo(QSize size) {
    QImage image(size,QImage::Format_RGBA8888);
    for(int y=0;y<size.height();++y) {
        auto* line=image.scanLine(y);
        const double v=(y+.5)/size.height();
        for(int x=0;x<size.width();++x) {
            const double u=(x+.5)/size.width(),lean=kLean*(v-.5);
            const auto c=area(u<1/3.+lean?0:u<2/3.+lean?1:2,v<.5+kLean*(u-.5)?0:1);
            line[x*4]=uchar(c.red());line[x*4+1]=uchar(c.green());line[x*4+2]=uchar(c.blue());line[x*4+3]=255;
        }
    }
    return image;
}
struct Offsets { double position{};double colour{};int borders{};int areas{}; }; // the largest found, and how many were in view

// `place` takes a point of the photo, both coordinates from 0 to 1, to a pixel position in both pictures. They are RGBA8888.
inline Offsets offsets(const QImage& a,const QImage& b,const QTransform& place) {
    Offsets result;
    const auto mean=[](const QImage& image,const QRect& r,int channel) {
        double sum=0;for(int y=r.top();y<=r.bottom();++y)for(int x=r.left();x<=r.right();++x)sum+=image.constScanLine(y)[x*4+channel];
        return sum/(double(r.width())*r.height());
    };
    for(int row=0;row<2;++row)for(int column=0;column<3;++column) {
        const auto r=place.mapRect(QRectF((column+.5)/3-.04,(row+.5)/2-.05,.08,.1)).toAlignedRect();
        if(!a.rect().contains(r))continue;
        ++result.areas;
        for(int channel=0;channel<3;++channel)result.colour=std::max(result.colour,std::abs(mean(a,r,channel)-mean(b,r,channel)));
    }
    // Where a border crosses a line of pixels: the share of the line that has the first colour.
    const auto border=[&](QPointF from,QPointF to) {
        constexpr int kReach=40;                                  // pixels on either side of the border
        const QPointF one=place.map(from),two=place.map(to);
        const bool horizontal=std::abs(two.y()-one.y())>std::abs(two.x()-one.x()); // it is crossed from left to right
        const auto r=QRectF(QPointF(std::min(one.x(),two.x()),std::min(one.y(),two.y())),QPointF(std::max(one.x(),two.x()),std::max(one.y(),two.y())))
            .adjusted(horizontal?-kReach:0,horizontal?0:-kReach,horizontal?kReach:0,horizontal?0:kReach).toAlignedRect();
        if(!a.rect().contains(r))return;
        ++result.borders;
        const auto position=[&](const QImage& image) {
            const int length=horizontal?r.width():r.height(),lines=horizontal?r.height():r.width();
            double best=0,where=0;
            for(int channel=0;channel<3;++channel) {
                const auto value=[&](int along,int line){return double(image.constScanLine(r.top()+(horizontal?line:along))[(r.left()+(horizontal?along:line))*4+channel]);};
                double first=0,last=0,all=0;
                for(int line=0;line<lines;++line) {
                    for(int i=0;i<8;++i){first+=value(i,line)/8;last+=value(length-1-i,line)/8;}
                    for(int i=0;i<length;++i)all+=value(i,line);
                }
                if(std::abs(first-last)>best){best=std::abs(first-last);where=(all-last*length)/(first-last);}
            }
            return where;
        };
        result.position=std::max(result.position,std::abs(position(a)-position(b)));
    };
    for(const double u:{1/3.,2/3.})for(const double v:{.25,.75})border({u+kLean*(v-.6),v-.1},{u+kLean*(v-.4),v+.1});
    for(const double u:{1/6.,.5,5/6.})border({u-.08,.5+kLean*(u-.58)},{u+.08,.5+kLean*(u-.42)});
    return result;
}
}
