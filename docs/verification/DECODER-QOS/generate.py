import sys, os, numpy as np
from PIL import Image
out=sys.argv[1]; os.makedirs(out,exist_ok=True)
rng=np.random.default_rng(7)
def photo(w,h):
    # Smooth shapes at several scales plus sensor-like noise, so both codecs work about as hard as on a photo.
    img=np.zeros((h,w,3),np.float32)
    for cells,amp in ((6,90),(40,40),(300,25)):
        small=rng.uniform(-1,1,(max(2,cells*h//w),cells,3)).astype(np.float32)
        for c in range(3): img[...,c]+=amp*np.asarray(Image.fromarray(small[...,c]).resize((w,h),Image.BICUBIC))
    for y in range(0,h,512):
        b=img[y:y+512]; b+=128+rng.normal(0,4,b.shape).astype(np.float32)
    return Image.fromarray(np.clip(img,0,255).astype(np.uint8))
for name,w,h in (('2',1632,1224),('24',6000,4000),('64',9248,6936)):
    im=photo(w,h)
    im.save(f'{out}/{name}mp.jpg',quality=90,subsampling=2)
    if name!='2': im.save(f'{out}/{name}mp.png',compress_level=6)
for f in sorted(os.listdir(out)): print(f,os.path.getsize(f'{out}/{f}')//1024,'KiB')
