#include "platforms.h"
#include <time.h>
#include "ReadWriter.h"
#include "filestruct.h"
#include "mediatyp.h"

#define SAFE_FREE(x) if(x) { My_free(x); x=NULL; }
#define sizeofmember(s, m) sizeof(((s*)0)->m)
#ifndef min
#define min(x, y) ((x)>(y)?(y):(x))
#endif

#define TAG_V264 0x34363276
///////////////////////////////////////////////////////////////////////////////////////////////
typedef struct {
    uint32_t	bufferSize;
    uint32_t	dataSize;
    unsigned char	*pBuf;
} MEMSTREAM;

static void InitMemStream(MEMSTREAM *pMS, uint32_t size)
{
    pMS->bufferSize = size;
    pMS->dataSize = 0;
    pMS->pBuf = (unsigned char*)My_malloc(size);
}
static void UninitMemStream(MEMSTREAM *pMS)
{
    if(pMS->pBuf)
    {
        My_free(pMS->pBuf);
        pMS->pBuf = NULL;
    }
}
static void MemStream_Write(MEMSTREAM *pMS, void *p, uint32_t len)
{
    if(pMS->dataSize + len > pMS->bufferSize)
    {
        pMS->pBuf = (unsigned char*)My_realloc(pMS->pBuf, pMS->bufferSize + 2000);
        pMS->bufferSize += 2000;
    }
    memcpy(pMS->pBuf + pMS->dataSize, p, len);
    pMS->dataSize += len;
}
///////////////////////////////////////////////////////////////////////////////////////////////
//OurWriter
typedef struct _OWIndex {
    uint32_t timeStamp;
    uint32_t offset;
} KEYFRAME_INDEX;

void WriteKeyFrameIndex(MEMSTREAM *pMS, uint32_t ts, uint32_t off)
{
    KEYFRAME_INDEX kfi;
    kfi.timeStamp = ts;
    kfi.offset = off;
    MemStream_Write(pMS, &kfi, sizeof(kfi));
}

typedef struct {
    uint32_t flag;		// = 1
    uint32_t extraOffset;	//索引,TAG内容的偏移, 8字节边界对齐
} EXTRADATA;

typedef struct OWData {
    SA_FILE *fp;
    SA_BOOL	bWriting;
    SA_BOOL	bNeverWriteV, bNeverWriteA;
    uint32_t	dwTs0, dwLastTs;
    int		iOffsetA;
    uint32_t	streamTypes;

    MEMSTREAM kfidxStream;
    MEMSTREAM tagStream;

    VIDEOFILEHEADER	vfhdr;
} OURWRITERDATA;

static int WriteN(void *ptr, int size, SA_FILE *fp)
{
    int total = 0;
    char *pc = (char*)ptr;
    while(size > 0)
    {
        int len = SA_fwrite(pc + total, 1, size, fp);
        if(len < 0) return -1;
        size -= len;
        total += len;
    }
    return total;
}

static int OurWriter_BeginWriting(const char *sFileName, uint32_t streamTypes, void **ppData)
{
    OURWRITERDATA *pData = (OURWRITERDATA*)My_calloc(sizeof(OURWRITERDATA), 1);
    if( (pData->fp = SA_fopen(sFileName, "wb")) )
    {
        VIDEOFILEHEADER *pHdr = &pData->vfhdr;

        pHdr->dwTag = TAG_V264;
        pHdr->dwSize = sizeof(VIDEOFILEHEADER);
        pHdr->dwVer = V264FILE_VERSION;
        pHdr->dwStreams = streamTypes;

        pHdr->tmStart = SA_time(NULL);

        pHdr->nSamplesPerSec = 8000;
        pHdr->nBitsPerSample = 16;
        pHdr->nChannels = 1;

        pHdr->dwExtra = 64;		//------ !!!

        pData->streamTypes = streamTypes;
        pData->dwTs0 = 0;
        pData->bNeverWriteV = pData->bNeverWriteA = SA_TRUE;
        pData->bWriting = SA_TRUE;

        WriteN(pHdr, sizeof(VIDEOFILEHEADER), pData->fp);	//先写入头，如果录像非正常中止，其它信息可以通过扫描文件重建
        SA_fseek(pData->fp, pHdr->dwExtra, SEEK_CUR);

        InitMemStream(&pData->kfidxStream, 4000);
        InitMemStream(&pData->tagStream, 2000);

        *ppData = pData;

        return 0;
    }

    My_free(pData);
    return E_CANNOTOPENFILE;
}

static int OurWriter_Write(uint32_t id_st, uint32_t timeStamp, unsigned char *buf, uint32_t len, uint32_t flag, void *data)
{
    //TRACE("st:%d, ts:%u\n", streamType, timeStamp);
    OURWRITERDATA *pWrtd = (OURWRITERDATA*)data;

    if(pWrtd && pWrtd->fp/* && (streamType & pWrtd->streamTypes)*/)
    {
        if(MEDIATYPE_IS_VIDEO((id_st&0xffff)))
        {
            if(pWrtd->bNeverWriteV) {
                if(pWrtd->bNeverWriteA)
                    pWrtd->dwTs0 = timeStamp;
                else if(timeStamp - pWrtd->dwTs0 > 0x10000000) //ts 回退
                    pWrtd->dwTs0 = timeStamp;
                pWrtd->bNeverWriteV = SA_FALSE;
                //pWrtd->vfhdr.tmStart = SA_time(NULL);
            }
            pWrtd->dwLastTs = timeStamp;
        }
        else if(MEDIATYPE_IS_AUDIO((id_st&0xffff)))
        {
            if(pWrtd->bNeverWriteA) {
                if(pWrtd->bNeverWriteV)
                    pWrtd->dwTs0 = timeStamp;
                else if(timeStamp - pWrtd->dwTs0 > 0x10000000)
                    pWrtd->dwTs0 = timeStamp;
                pWrtd->bNeverWriteA = SA_FALSE;
            }
            pWrtd->dwLastTs = timeStamp;
        }

        uint32_t offset = SA_ftell(pWrtd->fp);
        WriteN(&id_st, 4, pWrtd->fp);
        len += 8;	//包含时标和标志
        WriteN(&len, sizeof(uint32_t), pWrtd->fp);
        WriteN(&timeStamp, sizeof(uint32_t), pWrtd->fp);
        WriteN(&flag, sizeof(uint32_t), pWrtd->fp);
        len -= 8;
        WriteN(buf, len, pWrtd->fp);

        //index on video channel 0
        if( MEDIATYPE_IS_VIDEO(id_st) && (flag & STREAMFLAG_KEYFRAME) )
        {
            WriteKeyFrameIndex(&pWrtd->kfidxStream, timeStamp, offset);
        }

        return 0;
    }
    return E_OTHER;
}

static int OurWriter_WriteTag(const char *TagName, const void *Tag, uint32_t len, void *data)
{
    OURWRITERDATA *pWrtd = (OURWRITERDATA*)data;
    if(!pWrtd || !pWrtd->fp) return SA_FALSE;

    switch((long)TagName)
    {
//    case (long)TAG_CHANNELID:		pWrtd->vfhdr.dwChannel = (long)Tag; break;
    case (long)TAG_STARTTIME:		pWrtd->vfhdr.tmStart = (uint32_t)(long)Tag; break;
    case (long)TAG_ENDTIME:		pWrtd->vfhdr.tmEnd = (uint32_t)(long)Tag; break;
//    case (long)TAG_DEVICETYPEID:  pWrtd->vfhdr.dwDevTypeId = (uint32_t)(long)Tag; break;
    default:
                                 MemStream_Write(&pWrtd->tagStream, (void*)TagName, strlen(TagName) + 1);
                                 MemStream_Write(&pWrtd->tagStream, &len, sizeof(uint32_t));
                                 MemStream_Write(&pWrtd->tagStream, (void*)Tag, len);
                                 break;
    }
    return 0;
}
static void OurWriter_EndWriting(void *pData)
{
    if(pData)
    {
        OURWRITERDATA *pWrtd = (OURWRITERDATA*)pData;
        SA_FILE *fp = pWrtd->fp;
        pWrtd->fp = NULL;
        pWrtd->bWriting = SA_FALSE;
        if(fp)
        {
            EXTRADATA extra;
            uint32_t dw;

            extra.extraOffset = SA_ftell(fp);
            extra.flag = 1;

            dw = RECORD_STREAM_INDICES;
            WriteN(&dw, sizeof(dw), fp);
            WriteN(&pWrtd->kfidxStream.dataSize, sizeof(uint32_t), fp);
            WriteN(pWrtd->kfidxStream.pBuf, pWrtd->kfidxStream.dataSize, fp);

            dw = RECORD_STREAM_TAGS;
            WriteN(&dw, sizeof(dw), fp);
            WriteN(&pWrtd->tagStream.dataSize, sizeof(uint32_t), fp);
            WriteN(pWrtd->tagStream.pBuf, pWrtd->tagStream.dataSize, fp);

            //pWrtd->vfhdr.tmEnd = SA_time(NULL);
            pWrtd->vfhdr.tmEnd = pWrtd->vfhdr.tmStart + (pWrtd->dwLastTs-pWrtd->dwTs0)/1000;
            pWrtd->vfhdr.dwTs0 = pWrtd->dwTs0;
            SA_rewind(fp);
            WriteN(&pWrtd->vfhdr, pWrtd->vfhdr.dwSize, fp);
            WriteN(&extra, sizeof(extra), fp);

            SA_fclose(fp);
        }
        UninitMemStream(&pWrtd->kfidxStream);
        UninitMemStream(&pWrtd->tagStream);

        My_free(pData);
    }
}

///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
//OurReader
static int OurReader_Probe(const char *sFileName, FILEINFO *pFi);
static int OurReader_BeginReading(const char *sFileName, void **ppData);
static int OurReader_Read(uint32_t *streamType, uint32_t *timeStamp, unsigned char *buf, uint32_t *len, uint32_t *flag, void *data);
static int OurReader_ReadTag(const char *TagName, void *Tag, uint32_t *len, void *data);
static uint32_t OurReader_SeekKeyFrame(uint32_t timeStamp, void *data);
static void OurReader_EndReading(void *pData);


typedef struct  {
    uint32_t  streamType;
    uint32_t len;
    uint32_t timeStamp;
    uint32_t flag;
} FRAMEHEADER_v103;

typedef struct _ORData {
    SA_FILE	*fp;			//
    uint32_t	dwFileLength;	//文件长度(字节)
    uint32_t	dwDuration;		//以时间记的文件长度, 单位: ms
    EXTRADATA	*pExtra;

    uint32_t	dwDataOffset;	//第一包的文件偏移
    uint32_t	dwTs0;			//第一包的时标

    uint32_t	nKfi;
    KEYFRAME_INDEX *pKfi;

    unsigned char	*pTagBuf;
    uint32_t	dwTagBufferSize;
    //uint32_t	dwPos, dwTs;	//当前位置

    union {
        FRAMEHEADER_v103 frmhdr103;
        unsigned char			 clkahd[16];
    };

    VIDEOFILEHEADER vfhdr;
} OURREADERDATA;

static int OurReader_Probe(const char *sFileName, FILEINFO *pFi)
{
    VIDEOFILEHEADER vfhdr;
    SA_FILE *fp;
    uint32_t rlt = E_OK;

    if(pFi) memset(pFi, 0, sizeof(FILEINFO));

    fp = SA_fopen(sFileName, "rb");
    if(!fp) return E_CANNOTOPENFILE;
    SA_fread(&vfhdr, 1, sizeof(vfhdr), fp);
    if(vfhdr.dwTag != TAG_V264) rlt = E_BADFMT;
    else
        if(vfhdr.dwSize != sizeof(VIDEOFILEHEADER) || vfhdr.dwVer > V264FILE_VERSION
                || vfhdr.dwVer < 0x0102) rlt = E_BADVER;
    if(pFi)
    {
        SA_fseek(fp, 0, SEEK_END);
        pFi->dwFileLength = SA_ftell(fp);
        SA_fseek(fp, sizeof(vfhdr), SEEK_SET);

        pFi->dwDuration = vfhdr.tmEnd?(vfhdr.tmEnd - vfhdr.tmStart)*1000:0;

        pFi->nChannels = vfhdr.nChannels;
        pFi->nSamplesPerSec = vfhdr.nSamplesPerSec;
        pFi->nBitsPerSample = vfhdr.nBitsPerSample;

        //strncpy(pFi->cHost, vfhdr.cHost, sizeof(pFi->cHost));
        //strncpy(pFi->cDeviceName, vfhdr.cDeviceName, sizeof(pFi->cDeviceName));
        //pFi->dwChannel = vfhdr.dwChannel;
        //strncpy(pFi->cChannelName, vfhdr.cChannelName, sizeof(pFi->cChannelName));
        pFi->tmStart = vfhdr.tmStart;
        pFi->tmEnd = vfhdr.tmEnd;
        //pFi->dwDevTypeId = vfhdr.dwDevTypeId;
    }

    SA_fclose(fp);
    return rlt;
}
static int OurReader_BeginReading(const char *sFileName, void **ppData)
{
    SA_FILE *fp;
    VIDEOFILEHEADER vfhdr;

    fp = SA_fopen(sFileName, "rb");
    if(!fp) return E_CANNOTOPENFILE;

    SA_fread(&vfhdr, 1, sizeof(vfhdr), fp);
    if(vfhdr.dwTag != TAG_V264) 
    { 
        SA_fclose(fp); 
        return E_BADFMT; 
    }
    if( (vfhdr.dwSize != sizeof(VIDEOFILEHEADER)) || (vfhdr.dwVer > V264FILE_VERSION) || (vfhdr.dwVer < 0x0102) )
    {
        SA_fclose(fp);
        return E_BADVER;
    }

    OURREADERDATA *pRdd;

    pRdd = (OURREADERDATA*)My_calloc(sizeof(OURREADERDATA), 1);

    pRdd->dwDuration = (vfhdr.tmEnd - vfhdr.tmStart)*1000;
    if(!pRdd->dwDuration) pRdd->dwDuration = 1000;
    pRdd->dwTs0 = vfhdr.dwTs0;

    memcpy(&pRdd->vfhdr, &vfhdr, sizeof(vfhdr));

    if(pRdd->vfhdr.dwVer == 0x0103) vfhdr.dwExtra = 64;
    pRdd->pExtra = (EXTRADATA*)My_malloc(vfhdr.dwExtra);
    SA_fread(pRdd->pExtra, 1, vfhdr.dwExtra, fp);

    pRdd->dwDataOffset = SA_ftell(fp);
    SA_fseek(fp, 0, SEEK_END);

    pRdd->dwFileLength = SA_ftell(fp);
    SA_fseek(fp, pRdd->dwDataOffset, SEEK_SET);

    if(pRdd->vfhdr.dwVer >= 0x0103)
    {
        uint32_t st, len;
        int i;
        SA_fseek(fp, pRdd->pExtra->extraOffset, 0);
        for(i=0; i<2; i++)
        {
            if(SA_fread(&st, sizeof(uint32_t), 1, fp) != 1) break;
            if(SA_fread(&len, sizeof(uint32_t), 1, fp) != 1) break;
            if(st == RECORD_STREAM_INDICES)
            {
                pRdd->pKfi = (KEYFRAME_INDEX*)My_malloc(len);
                if(SA_fread(pRdd->pKfi, 1, len, fp) != len)
                {
                    SAFE_FREE(pRdd->pKfi);
                    break;
                }
                pRdd->nKfi = len / sizeof(KEYFRAME_INDEX);
            }
            else if(st == RECORD_STREAM_TAGS)
            {
                pRdd->pTagBuf = (unsigned char*)My_malloc(len);
                SA_fread(pRdd->pTagBuf, 1, len, fp);
                pRdd->dwTagBufferSize = len;
            }
        }
    }

    SA_fseek(fp, pRdd->dwDataOffset, 0);

    pRdd->fp = fp;
    *ppData = pRdd;

    return E_OK;
}

static int OurReader_GetFileInfo(FILEINFO *pFi, void *data)
{
    OURREADERDATA *pRdd = (OURREADERDATA*)data;

    pFi->dwFileLength = pRdd->dwFileLength;
    pFi->dwDuration = pRdd->dwDuration;
    pFi->nChannels = pRdd->vfhdr.nChannels;
    pFi->nSamplesPerSec = pRdd->vfhdr.nSamplesPerSec;
    pFi->nBitsPerSample = pRdd->vfhdr.nBitsPerSample;
    //pFi->dwDevTypeId = pRdd->vfhdr.dwDevTypeId;

    //strncpy(pFi->cHost, pRdd->vfhdr.cHost, sizeof(pFi->cHost));
    //strncpy(pFi->cDeviceName, pRdd->vfhdr.cDeviceName, sizeof(pFi->cDeviceName));
    //pFi->dwChannel = pRdd->vfhdr.dwChannel;
    //strncpy(pFi->cChannelName, pRdd->vfhdr.cChannelName, sizeof(pFi->cChannelName));
    pFi->tmStart = pRdd->vfhdr.tmStart;
    pFi->tmEnd = pRdd->vfhdr.tmEnd;
    //pFi->dwDevTypeId = pRdd->vfhdr.dwDevTypeId;

    return E_OK;
}
static int OurReader_LookAhead(uint32_t *streamType, uint32_t *timeStamp, uint32_t *flag, uint32_t *size, void *data)
{
    OURREADERDATA *pRdd = (OURREADERDATA*)data;
    if(pRdd->vfhdr.dwVer >= 0x103)
    {
        if(pRdd->pExtra->extraOffset && SA_ftell(pRdd->fp) >= pRdd->pExtra->extraOffset) 
            return E_EOF;
        if(pRdd->frmhdr103.streamType == 0)
        {
            if(SA_fread(&pRdd->frmhdr103, 1, sizeof(FRAMEHEADER_v103), pRdd->fp) != sizeof(FRAMEHEADER_v103)) 
                return E_EOF;
            pRdd->frmhdr103.timeStamp -= pRdd->dwTs0;
        }
        if((pRdd->frmhdr103.streamType&0xffff) > 100) 
        {
            char tmpBuf[1024];
            int len, i;
            int nBytesInBuffer = 0;
            while(1)
            {
                if(pRdd->pExtra->extraOffset && SA_ftell(pRdd->fp) >= pRdd->pExtra->extraOffset)
                    return E_EOF;
                len = SA_fread(tmpBuf + nBytesInBuffer, 1, sizeof(tmpBuf) - nBytesInBuffer, pRdd->fp);
                if(len == 0) return E_EOF;
                nBytesInBuffer += len;

                for(i=0; i<nBytesInBuffer-4; i++)
                {
                    if(tmpBuf[i] == 1 && tmpBuf[i+1] == 0 && tmpBuf[i+2] == 0 && tmpBuf[i+3] == 0)
                    {
                        break;
                    }
                }
                if(i < nBytesInBuffer - 4)
                {
                    SA_fseek(pRdd->fp, i - nBytesInBuffer, SEEK_CUR);
                    if(SA_fread(&pRdd->frmhdr103, sizeof(FRAMEHEADER_v103), 1, pRdd->fp) != 1) 
                        return E_EOF;
                    break;
                }
                else
                {
                    memcpy(tmpBuf, tmpBuf+i, 4);
                    nBytesInBuffer = 4;
                }
            }
        }
        //	return E_EOF;

        *streamType = pRdd->frmhdr103.streamType;
        *timeStamp = pRdd->frmhdr103.timeStamp;
        *size = pRdd->frmhdr103.len - 8;
        *flag = pRdd->frmhdr103.flag;
    }

    return E_OK;
}
static int OurReader_Read(uint32_t *streamType, uint32_t *timeStamp, unsigned char *buf, /*INOUT*/uint32_t *size, uint32_t *flag, void *data)
{
    uint32_t len, rlt;
    OURREADERDATA *pRdd = (OURREADERDATA*)data;

    if(pRdd->vfhdr.dwVer >= 0x0103)	//新的文件版本 >= 0x0103
    {
        if(pRdd->pExtra->extraOffset && SA_ftell(pRdd->fp) >= pRdd->pExtra->extraOffset)
            return E_EOF;
        if(pRdd->frmhdr103.streamType == 0)
        {
            rlt = OurReader_LookAhead(streamType, timeStamp, flag, &len, data);
            if(rlt != 0) return rlt;
        }
        else
        {
            len = pRdd->frmhdr103.len - 8;
            *streamType = pRdd->frmhdr103.streamType;
            *timeStamp = pRdd->frmhdr103.timeStamp;
            *flag = pRdd->frmhdr103.flag;
        }
        if(*size < len)	{ *size = len; return E_BUFFERTOOSMALL;	}

        if(MEDIATYPE_IS_VIDEO((*streamType&0xffff)) || MEDIATYPE_IS_AUDIO((*streamType&0xffff)))
        {
            if(SA_fread(buf, 1, len, pRdd->fp) != len) 
                return E_EOF;
        }
        else
            //SA_fseek(pRdd->fp, len, SEEK_CUR);
            return E_EOF;
        pRdd->frmhdr103.streamType = 0;		//Cached Header 数据无效
    }

    *size = len;
    return E_OK;
}

static int _strnlen(const char *s, int size)
{
    int i;
    for(i=0; i<size; i++) if(!*s) break;
    return i;
}
static int OurReader_ReadTag(const char *TagName, void *Tag, /*INOUT*/uint32_t *len, void *data)
{
    int size, off;
    char *pTag;
    OURREADERDATA *pRdd = (OURREADERDATA*)data;

    switch((long)TagName)
    {
#if 0
    case (long)TAG_HOST:
        pTag = pRdd->vfhdr.cHost;
        size = _strnlen(pRdd->vfhdr.cDeviceName, sizeof(pRdd->vfhdr.cHost));
        break;

    case (long)TAG_CHANNELNAME:
        pTag = pRdd->vfhdr.cChannelName;
        size = _strnlen(pRdd->vfhdr.cDeviceName, sizeof(pRdd->vfhdr.cChannelName));
        break;

    case (long)TAG_CHANNELID:
    case (long)TAG_DEVICETYPEID:
#endif
    case (long)TAG_STARTTIME:
    case (long)TAG_ENDTIME:
        if(!Tag) { *len = 4; return E_OK; }
        if(*len < 4) { *len = 4; return E_BUFFERTOOSMALL; }
        switch((long)TagName)
        {
        //case (long)TAG_CHANNELID: memcpy(Tag, &pRdd->vfhdr.dwChannel, 4); break;
        //case (long)TAG_DEVICETYPEID: memcpy(Tag, &pRdd->vfhdr.dwDevTypeId, 4); break;
        case (long)TAG_STARTTIME: memcpy(Tag, &pRdd->vfhdr.tmStart, 4); break;
        case (long)TAG_ENDTIME:	memcpy(Tag, &pRdd->vfhdr.tmEnd, 4); break;
        }
        return E_OK;

    default:
        pTag = NULL;
        for(off = 0; off < pRdd->dwTagBufferSize; )
        {
            char *s = (char*)pRdd->pTagBuf + off;
            off += strlen(s) + 1;
            memcpy(&size, pRdd->pTagBuf + off, sizeof(uint32_t));
            if(strcmp(s, TagName) == 0)
            {
                pTag = (char*)pRdd->pTagBuf + off + sizeof(uint32_t);
                break;
            }
            off += sizeof(uint32_t) + size;
        }
        if(!pTag) return E_TAGNOTEXISTED;
    }

    if(*len < size) return E_BUFFERTOOSMALL;
    *len = size + 1;
    if(Tag)
    {
        memcpy(Tag, pTag, size);
    }

    return E_OK;
}

static uint32_t OurReader_SeekKeyFrame(uint32_t timeStamp, void *data)
{
    OURREADERDATA *pRdd = (OURREADERDATA*)data;

    memset(pRdd->clkahd, 0, 16);	//LookAhead() 缓冲无效

    if(pRdd->nKfi == 0 || pRdd->vfhdr.dwVer == 0x0102)	//没有索引
    {
        SA_fseek(pRdd->fp, pRdd->dwDataOffset, 0);
        return 0;
    }
    else
    {
        KEYFRAME_INDEX *pKfi = pRdd->pKfi;
        int low, hi, mid;
        low = mid = 0; hi = pRdd->nKfi - 1;
        while(low < hi)
        {
            mid = (low + hi)/2;
            if(pKfi[mid].timeStamp > timeStamp) hi = mid - 1;
            else if(pKfi[mid].timeStamp < timeStamp) low = mid + 1;
            else break;
        }
        if(mid < 0) mid = 0;
        hi = pRdd->nKfi - 1;
        if(pKfi[mid].timeStamp < timeStamp)
            for( ; mid < hi && pKfi[mid].timeStamp < timeStamp; mid++);
        for(; mid > 0 && pKfi[mid].timeStamp > timeStamp; mid--);

        SA_fseek(pRdd->fp, pKfi[mid].offset, 0);
        return pKfi[mid].timeStamp;
    }
}
static void OurReader_EndReading(void *pData)
{
    if(pData)
    {
        OURREADERDATA *pRdd = (OURREADERDATA*)pData;
        SA_fclose(pRdd->fp);
        My_free(pRdd->pExtra);
        My_free(pRdd->pKfi);
        My_free(pRdd->pTagBuf);
        My_free(pData);
    }
}

//=======================================================================================
///////////////////////////////////////////////////////////////////////////////////////
int DefaultRepair(const char *fn)
{
    OURREADERDATA *pRdd;

    uint32_t rlt;
    if( (rlt = OurReader_BeginReading(fn, (void**)&pRdd)) ) return rlt;

    if(pRdd->pKfi) //不需要修复
    {
        OurReader_EndReading(pRdd);
        return 0;
    }

    uint32_t st, ts, len, flag, offset;
    MEMSTREAM kfidxStrm;
    unsigned char *buf;

    InitMemStream(&kfidxStrm, 4*1024);
    buf = (unsigned char*)My_malloc(64 << 10);

    offset = SA_ftell(pRdd->fp);
    len = 64 << 10;
    while( (rlt = OurReader_Read(&st, &ts, buf, &len, &flag, pRdd)) == 0)
    {
        if( MEDIATYPE_IS_VIDEO(st) && (flag & STREAMFLAG_KEYFRAME) )
        {
            WriteKeyFrameIndex(&kfidxStrm, ts, offset);
        }

        offset = SA_ftell(pRdd->fp);
        len = 64 << 10;
    }
    My_free(buf);
    OurReader_EndReading(pRdd);
    if(rlt != E_EOF) return rlt;

    VIDEOFILEHEADER vfhdr;
    SA_FILE *fp;
    EXTRADATA extra;

    fp = SA_fopen(fn, "r+b");
    if(!fp) {
        printf("can not open %s for writing\n", fn);
        return -1;
    }

    SA_fread(&vfhdr, sizeof(vfhdr), 1, fp);
    vfhdr.tmEnd = vfhdr.tmStart + ts / 1000;
    extra.flag = 1;
    extra.extraOffset = SA_GetFileLength(fn);

    SA_fseek(fp, 0, SEEK_SET);
    WriteN(&vfhdr, sizeof(vfhdr), fp);
    WriteN(&extra, sizeof(extra), fp);
    SA_fflush(fp);

    SA_fseek(fp, 0, SEEK_END);
    flag = RECORD_STREAM_INDICES;
    WriteN(&flag, sizeof(uint32_t), fp);
    WriteN(&kfidxStrm.dataSize, sizeof(uint32_t), fp);
    WriteN(kfidxStrm.pBuf, kfidxStrm.dataSize, fp);
    UninitMemStream(&kfidxStrm);
    SA_fclose(fp);

    return 0;
}

///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
static WRITER OurWriter = {
    OurWriter_BeginWriting,
    OurWriter_Write,
    OurWriter_WriteTag,
    OurWriter_EndWriting,
};

static READER OurReader = {
    OurReader_Probe,
    OurReader_BeginReading,
    OurReader_GetFileInfo,
    NULL,
    OurReader_LookAhead,
    OurReader_Read,
    OurReader_ReadTag,
    OurReader_SeekKeyFrame,
    OurReader_EndReading
};
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
static READER *s_pReaders = &OurReader;
static WRITER *s_pWriter = &OurWriter;

WRITER *GetWriter()
{
    return s_pWriter;
}

void SetWriter(WRITER *pWrtr)
{
    s_pWriter = pWrtr;
}

SA_BOOL RegisterReader(READER *pRdr)
{
    READER *p = s_pReaders;
    while(p)
    {
        if(p == pRdr) return SA_TRUE;
        p = p->next;
    }
    pRdr->next = NULL;
    s_pReaders = pRdr;
    return SA_TRUE;
}

READER *FindSuitableReader(const char *sFileName, FILEINFO *pFi)
{
    READER *pRdr = s_pReaders;
    while(pRdr)
    {
        if(pRdr->Probe(sFileName, pFi) == E_OK) return pRdr;
        pRdr = pRdr->next;
    }
    return NULL;
}
WRITER* GetDefaultWriter()
{
    return &OurWriter;
}
READER *GetDefaultReader()
{
    return &OurReader;
}
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////
