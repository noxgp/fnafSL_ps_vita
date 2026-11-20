import struct, zlib, io
import numpy as np
from PIL import Image
def decode(fmt, w, h, data):
    """returns RGBA uint8 array (h,w,4)"""
    if fmt==5:
        im=Image.open(io.BytesIO(data)).convert('RGB')
        a=np.array(im); out=np.empty((h,w,4),np.uint8); out[:,:,:3]=a[:h,:w]; out[:,:,3]=255; return out
    raw=zlib.decompress(data)
    if fmt==0:
        stride=len(raw)//h
        a=np.frombuffer(raw,np.uint8).reshape(h,stride)[:, :w*4].reshape(h,w,4)
        return a.copy()
    stride=len(raw)//h
    v=np.frombuffer(raw,np.uint8).reshape(h,stride)[:, :w*2].copy().view('<u2').reshape(h,w)
    out=np.empty((h,w,4),np.uint8)
    if fmt==1: # RGBA4444
        out[:,:,0]=((v>>12)&15)*17; out[:,:,1]=((v>>8)&15)*17; out[:,:,2]=((v>>4)&15)*17; out[:,:,3]=(v&15)*17
    elif fmt==2: # RGBA5551
        out[:,:,0]=((v>>11)&31)*255//31; out[:,:,1]=((v>>6)&31)*255//31; out[:,:,2]=((v>>1)&31)*255//31; out[:,:,3]=(v&1)*255
    elif fmt==4: # RGB565
        out[:,:,0]=((v>>11)&31)*255//31; out[:,:,1]=((v>>5)&63)*255//63; out[:,:,2]=(v&31)*255//31; out[:,:,3]=255
    return out
def iter_images(d, pos):
    p=pos; ns,n=struct.unpack_from('<HH',d,p); p+=4
    for i in range(n):
        h=struct.unpack_from('<H',d,p)[0]; p+=2
        hdr=struct.unpack_from('<8h',d,p); p+=16
        sz=struct.unpack_from('<i',d,p)[0]; p+=4
        yield h,hdr,d[p:p+sz]; p+=sz
