#ifndef LOADBMP_H_F3GC2D4X
#define LOADBMP_H_F3GC2D4X

#ifdef __cplusplus
extern "C" {
#endif

#include "platforms.h"

//
//OSD颜色格式：
//
typedef enum { 
	OCF_RGB565 = 1,
	OCF_RGB1555 = 2,
	OCF_RGB4444 = 4,
	OCF_RGB24 = 8,
	OCF_RGB32 = 0x10
	//,...
} DDIOSDCOLORFMT;

typedef uint32_t COLORREF;
#define RGBA(r,g,b,a)      ((COLORREF)(((uint8_t)(b)|((uint16_t)((uint8_t)(g))<<8))|(((uint32_t)(uint8_t)(r))<<16)|(((uint32_t)(uint8_t)(a))<<24)))
//#define RGB(r,g,b)         ((COLORREF)(((uint8_t)(r)|((uint16_t)((uint8_t)(g))<<8))|(((uint32_t)(uint8_t)(b))<<16)))

#define GetBValue(rgb)      ((uint8_t)(rgb))
#define GetGValue(rgb)      ((uint8_t)(((uint16_t)(rgb)) >> 8))
#define GetRValue(rgb)      ((uint8_t)((rgb)>>16))
#define GetAValue(rgba)     ((uint8_t)((rgba)>>24))

typedef struct _tagOSDIMAGE
{
    DDIOSDCOLORFMT ocf;
    int       bpp; //bytes per pixel
	uint32_t	width;
	uint32_t	height;
    uint32_t  line_stride;
	uint8_t*	pBuff;
	uint32_t	size;	//size of buffer
} OSDIMAGE;


//14B
typedef struct tagBITMAPFILEHEADER { 
  uint16_t    bfType; 	//"BM"
  uint32_t    bfSize; 
  uint16_t    bfReserved1; 
  uint16_t    bfReserved2; 
  uint32_t    bfOffBits; 
}__attribute__((__packed__))  BITMAPFILEHEADER, *PBITMAPFILEHEADER;

#define BI_RGB         0L
#define BI_BITFIELDS   3L
//40B
typedef struct tagBITMAPINFOHEADER{
  uint32_t   biSize; 
  uint32_t   biWidth; 
  uint32_t   biHeight; 
  uint16_t   biPlanes; 
  uint16_t   biBitCount; 
  uint32_t   biCompression; 
  uint32_t   biSizeImage; 
  uint32_t   biXPelsPerMeter; 
  uint32_t   biYPelsPerMeter; 
  uint32_t   biClrUsed; 
  uint32_t   biClrImportant; 
}__attribute__((__packed__))  BITMAPINFOHEADER, *PBITMAPINFOHEADER;

typedef struct tagRGBQUAD {
  uint8_t     rgbBlue; 
  uint8_t     rgbGreen; 
  uint8_t     rgbRed; 
  uint8_t     rgbReserved; 
} RGBQUAD; 

typedef struct tagBITMAPINFO { 
  BITMAPINFOHEADER bmiHeader; 
  RGBQUAD          bmiColors[0];
} BITMAPINFO, *PBITMAPINFO;

#define LBEF_INFOONLY  1
#define LBEF_LOADBITS  0
//return: 1 - success; 0 - failed
SA_BOOL oiLoadBitmapEx(OSDIMAGE *oi, const char *file, int flag);
#define oiLoadBitmap(oi, file) oiLoadBitmapEx(oi, file, LBEF_LOADBITS)
void oiFreeImage(OSDIMAGE *pOi);

COLORREF oiGetPixel(const OSDIMAGE *oi, int x, int y);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* end of include guard: LOADBMP_H_F3GC2D4X */
