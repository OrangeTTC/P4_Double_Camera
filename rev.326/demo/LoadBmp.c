#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "LoadBmp.h"

SA_BOOL oiLoadBitmapEx(OSDIMAGE *oi, const char *file, SA_BOOL info_only)
{
    memset(oi, 0, sizeof(*oi));
    oi->pBuff = NULL;
    FILE *fp = fopen(file, "rb");
    if(!fp) { fprintf(stderr, "%s: can not open %s for reading\n", __FUNCTION__, file); return SA_FALSE; }

    SA_BOOL bRet = SA_FALSE;
    BITMAPFILEHEADER bfh;
    BITMAPINFOHEADER bih;

    if(fread(&bfh, sizeof(bfh), 1, fp) != 1 || bfh.bfType != ((((int)'M')<<8) | 'B') || fread(&bih, 1, sizeof(bih), fp) != sizeof(bih))
    {
        fprintf(stderr, "%s: invalid bmp file\n", __FUNCTION__);
        goto failed;
    }
    if( bih.biBitCount < 16 || (bih.biCompression != 0/*BI_RGB*/ && bih.biCompression != BI_BITFIELDS) ) {
        fprintf(stderr, "Only uncompressed 16/24/32 bits color is supported.\n");
        goto failed;
    }
    if(bih.biWidth & 1) {
        fprintf(stderr, "Width of picture should be multiple of 2\n");
    }

    oi->bpp = bih.biBitCount/8;
    switch(bih.biBitCount)
    {
        case 16:
            if(bih.biCompression == BI_RGB) oi->ocf = OCF_RGB1555;
            else {
                uint32_t bmiColors[3];
                fread(bmiColors, sizeof(uint32_t), 3, fp);
                if(bmiColors[2] == 0x0f00 && bmiColors[1] == 0x00f0 && bmiColors[0] == 0x000f)
                    oi->ocf = OCF_RGB4444;
                else if(bmiColors[2] == 0x7c00 && bmiColors[1] == 0x03e0 && bmiColors[0] == 0x001f)
                    oi->ocf = OCF_RGB1555;
                else if(bmiColors[2] == 0x7c00 && bmiColors[1] == 0x07e0 && bmiColors[0] == 0xf800)
                    oi->ocf = OCF_RGB565;
                else {
                    fprintf(stderr, "Only 16-bits bitmap of rgb555/rgb565/rgb4444 is supported.\n");
                    goto failed;
                }
            }
            break;
        case 24: oi->ocf = OCF_RGB24; break;
        case 32: oi->ocf = OCF_RGB32; break;
        default:
                 return SA_FALSE;
    }

    oi->width = bih.biWidth;
    oi->height = bih.biHeight>0?bih.biHeight:-bih.biHeight;
    oi->line_stride = oi->bpp==3?((oi->width*oi->bpp+3)&0xfffffffc):oi->width*oi->bpp;
    int size = oi->line_stride * oi->height;
    fseek(fp, 0, SEEK_END);
    int flen = ftell(fp);
    if(flen - bfh.bfOffBits < size) {
        fprintf(stderr, "file is truncated ?\n");
        goto failed;
    }

    oi->size = size;

    if(info_only)
        oi->pBuff = NULL;
    else
    {
        fseek(fp, bfh.bfOffBits, SEEK_SET);
        oi->pBuff = (unsigned char*)malloc(size);
        int i;
        if(bih.biHeight > 0) //bottom-top scan lines
        {
            for(i = bih.biHeight-1; i>=0; i--)
            {
                fread(oi->pBuff + oi->line_stride*i, 1, oi->line_stride, fp);
            }
        }
        else
        {
            fread(oi->pBuff, 1, size, fp);
        }
    }
    bRet = SA_TRUE;

failed:
    fclose(fp);

    return bRet;
}

COLORREF oiGetPixel(const OSDIMAGE *oi, int x, int y)
{
    if(x >= oi->width || y >= oi->height) return 0;
    uint32_t color;
    switch(oi->ocf)
    {
        case OCF_RGB1555:
            color = *((uint16_t*)(oi->pBuff + y*oi->line_stride + 2*x));
            return RGBA(((color>>10)&0x1f)<<3, ((color>>5)&0x1f)<<3, (color&0x1f)<<3, (color&0x8000)?0xff:0);

        case OCF_RGB565:
            color = *((uint16_t*)(oi->pBuff + y*oi->line_stride + 2*x));
            return RGBA(((color>>11)&0x1f)<<3, ((color>>5)&0x3f)<<2, (color&0x1f)<<3, 0);
        case OCF_RGB4444:
            color = *((uint16_t*)(oi->pBuff + y*oi->line_stride + 2*x));
            return RGBA(((color>>8)&0x0f)<<4, ((color>>4)&0x0f)<<4, (color&0x0f)<<4, ((color>>12)&0x0f)<<4);

        case OCF_RGB24:
            {
                uint8_t *pRgb = oi->pBuff + y*oi->line_stride + 3*x;
                return RGBA(pRgb[2], pRgb[1], pRgb[0], 0);
            }
            break;
        case OCF_RGB32:
            return *((uint32_t*)(oi->pBuff + y*oi->line_stride + 4*x));
    }
    return 0;
}

void oiFreeImage(OSDIMAGE *pOi)
{
    if(pOi->pBuff) {
        free(pOi->pBuff);
        pOi->pBuff = NULL;
    }
}


