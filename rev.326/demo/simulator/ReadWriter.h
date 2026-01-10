#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "platforms.h"

/* Error for file Read&Write */
#if 1
#define E_OK				0
#define E_BADFMT			-1101	//bad file format
#define E_BADVER			-1102	//bad file version
#define E_TAGNOTEXISTED		-1103	//has no such tag
#define E_BUFFERTOOSMALL	-1104	//size of buffer is less than size of frame
#define E_EOF				-1105	//end of file
#define E_CANNOTOPENFILE	-1106	//
#define E_WAITDATA			-1107	//RemoteReader is waiting for next frame
#define E_CONFUSED_TS		-1109
#define E_WRITEFILE         -1110
#define E_OTHER             -1111
#endif

//Stream type in v264 file
#define RECORD_STREAM_INVALID	0
#define RECORD_STREAM_VIDEO		1
#define RECORD_STREAM_AUDIO		2
#define RECORD_STREAM_INDICES	0xA1
#define RECORD_STREAM_TAGS		0xA2

//Version of v264 file
#define V264FILE_VERSION	0x0103

//frame flag
#define STREAMFLAG_KEYFRAME	1

/*extra info*/
#define TAG_DESC        (const char*)1		//string
//#define TAG_HOST		(const char*)2		//string
//#define TAG_CHANNELNAME		(const char*)3		//string
//#define TAG_CHANNELID		(const char*)4		//uint
#define TAG_STARTTIME		(const char*)5		//unsigned long
#define TAG_ENDTIME		(const char*)6		//unsigned long
//#define TAG_DEVICETYPEID	(const char*)7		//unsigned long
//"EVENTx"(x = 0,1,2...)
//	Content: Time + Type + Event_related_data
//			- IO_EVENT: Time + IO_EVENT + channel number(1)
//			- MD_EVENT: Time + MD_EVENT
//			- AB_EVENT: Time + AB_EVENT + AB event detail(N)
typedef struct {
	uint32_t timeStamp;
	uint32_t  event;
	uint32_t  inputChannel;		//event = IO_EVENT
} EVENTTAG;

typedef struct _Writer {
	int (*BeginWriting)(const char* sFileName, uint32_t streamTypes, void** ppData);
	int (*Write)(uint32_t streamType, uint32_t timeStamp, unsigned char *buf, uint32_t len, uint32_t flag, void *data);
	int (*WriteTag)(const char *TagName, const void *Tag, uint32_t len, void *data);
	void (*EndWriting)(void *pData);
	SA_BOOL (*GetCurrentLength)(uint32_t *len, uint32_t *tlen, void *pData);
} WRITER;


typedef struct _FileInfo {
	uint32_t tmStart;	//UTC
	uint32_t tmEnd;		//UTC
	uint32_t dwFileLength;
	uint32_t dwDuration;		//unit: ms
	uint32_t	nSamplesPerSec;
	uint32_t	nBitsPerSample;
	uint32_t	nChannels;
} FILEINFO;

typedef struct _Reader {
	int (*Probe)(const char *sFileName, FILEINFO *pFi);
	int (*BeginReading)(const char *sFileName, void **ppData);
	int (*GetFileInfo)(FILEINFO *pFi, void *data);
	int (*GetDownloadProgress)(uint32_t *ts, uint32_t *len, void *pData);
	int (*LookAhead)(uint32_t *streamType, uint32_t *timeStamp, uint32_t *flag, uint32_t *size, void *data);	//Get info returned in next read
	int (*Read)(uint32_t *streamType, uint32_t *timeStamp, unsigned char *buf, /*INOUT*/uint32_t *len, uint32_t *flag, void *data);
	int (*ReadTag)(const char *TagName, void *Tag, uint32_t *len, void *data);
	uint32_t (*SeekKeyFrame)(uint32_t timeStamp, void *data);		//Locate to the nearest keyframe before timeStamp. return timeStamp of such keyframe. return the first keyframe if the implementation does not support(timeStamp == 0)
	void (*EndReading)(void *pData);

	struct _Reader *next;
} READER;


WRITER* GetDefaultWriter();
WRITER *GetWriter();
void SetWriter(WRITER *pWrtr);

READER *GetDefaultReader();
READER* GetDefaultRemoteReader();
SA_BOOL RegisterReader(READER *pReader);
READER *FindSuitableReader(const char *sFileName, FILEINFO *pFi);

int DefaultRepair(const char *fn);
//=======================================================================================
//=======================================================================================
#ifdef __cplusplus
}
#endif

