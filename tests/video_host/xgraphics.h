#pragma once
// The stand-in samples swizzled textures in row order, so copy rows.
inline void XGSwizzleRect(const void *src,int pitch,void*,void *dst,int w,int h,void*,int bpp){
    for(int y=0;y<h;++y)std::memcpy((char*)dst+y*w*bpp,(const char*)src+y*pitch,w*bpp);
}
