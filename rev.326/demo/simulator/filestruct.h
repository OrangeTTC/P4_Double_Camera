// FileStruct.h: interface for the FileStruct class.
//
//////////////////////////////////////////////////////////////////////

#if !defined(AFX_FILESTRUCT_H__7B576E73_39ED_4AE0_8187_9399B64A7B68__INCLUDED_)
#define AFX_FILESTRUCT_H__7B576E73_39ED_4AE0_8187_9399B64A7B68__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000


typedef struct _tagDVSEVENT { uint32_t type; uint32_t dwTime; } DVSEVENT;
typedef
struct _tagVideoFileHeader {
	uint32_t dwTag;
	uint32_t dwSize;
	uint32_t dwVer;
	uint32_t dwStreams; //ignored
    uint32_t nTrack;
    uint32_t dwIdMt[8];
    uint32_t dwTs0;
	char  dummy[60];
	uint32_t tmStart;	//UTC
	uint32_t tmEnd;	//UTC
	uint32_t dwDevTypeId;
	uint32_t nSamplesPerSec;
	uint32_t nBitsPerSample;
	uint32_t nChannels;
	uint32_t dwExtra;
} VIDEOFILEHEADER_V102;

#define VIDEOFILEHEADER VIDEOFILEHEADER_V102

#define VALIDATEV264_OK		0
#define VALIDATEV264_BADFMT	1
#define VALIDATEV264_BADVER	2

extern int ValidateV264File(const char * sFileName);
extern int ValidateV264Header(VIDEOFILEHEADER *pHdr);

#endif // !defined(AFX_FILESTRUCT_H__7B576E73_39ED_4AE0_8187_9399B64A7B68__INCLUDED_)
