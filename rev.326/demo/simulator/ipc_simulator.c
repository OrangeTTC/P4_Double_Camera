/*
 * IPC 模拟程序.
 *
 * 同硬件无关，实时和回放音视频来自录像文件
 *
 */

#include <sys/types.h>
#include "platforms.h"
#include "ReadWriter.h"
#include "TgCloudApi.h"
#include "mediatyp.h"
#include "ipc_simulator.h"
#include "ipc_tool.h"
#include "logfile.h"

int sdc_total = 1024, sdc_free = 512;  //sd卡容量

static FILEINFO pb_fi;
static int PBFILE_GAP = 60; //seconds

static char g_strDataDir[64];
//返回文件时长:秒
static int GetPbFileLen() { return pb_fi.dwDuration/1000; }

extern time_t _t_evtlst_start, _t_scaled_start; //见后面的说明

#define MAX_FILES 32
struct FileLists {
    char prefix[16];
    int nFiles;
    char *Files[MAX_FILES];
};

const char *GetFileRandom(int index, struct FileLists *pLists)
{
    if(pLists && pLists->nFiles > 0)
    {
        static char _filename[64];
        if(index >= 0) {
            sprintf(_filename, "%s%d.jpg", pLists->prefix, index+1);
            return _filename;
        }
#if 0
        else
            return pLists->Files[(index < pLists->nFiles)?index:(pLists->nFiles-1)];
#endif
        else
            return pLists->Files[rand()%pLists->nFiles];
    }
    return NULL;
}
void FreeFileLists(struct FileLists *p)
{
    int i;
    for(i=0; i<p->nFiles; i++) My_free(p->Files[i]);
}
void FileListsAdd(struct FileLists *p, const char *file)
{
    if(p->nFiles < MAX_FILES)
        p->Files[p->nFiles++] = My_strdup(file);
}

struct FileLists vThumbFiles = { "thumb" }, vAiFiles = { "ai" }, vMdFiles = { "md" }, vSdFiles = { "sd" };

static READER *g_pReader;
enum { PLAYERSTATE_STOP, PLAYERSTATE_RUNNING, PLAYERSTATE_PAUSED };
struct media_channel {
    SA_HTHREAD thd;
    int stream; //live stream(0 or 1). -1 for playback
    p2phandle_t handle;
    int state;
    void *pRData;
    int req_iframe;
    int channel;

    /* for playback */
    time_t t_pb_loc;
    int pb_xrate, timescaled;
    uint32_t ts0;
    int bSingleFileMode;
};
#define TIMESCALE 4 // xrate
#define TIMESCALED(p) ((p)->timescaled)

#define MAX_VCHANNEL 4
static struct media_channel _media_chs[MAX_VCHANNEL][2]; //live media. max 4 channels, each with main & secondary streams
static int videoonly;
static char ipc_addr[16]; //ip of ipc simulator
static int ipc_port = 8001;

static SA_THREAD_RETTYPE media_thread(void *p)
{
    char tname[16];
    int err;
	uint32_t mt, ts, len, flag, ts0/**/;
    uint32_t ts_f0/*文件第一帧对应的ts*/;
    uint32_t buf_siz = 200*1024;
    unsigned char *frame_buff = NULL;
    struct media_channel *pChn = (struct media_channel*)p;
    int xrate = 0;

    sprintf(tname, "media%d.%d", pChn->channel, pChn->stream);
    SA_SET_CURRENT_THREAD_NAME(tname);

    const char cc[] = { '-', '\\', '|', '/' };
    int ind = 0;
    ts0 = pChn->ts0;
    ts_f0 = 0;
    unsigned int tick0, tick;
    tick0 = SA_GetTickCount();
    int got_frame = 0, wait_iframe = 0;
	while(pChn->state)
    {
        if( !frame_buff && !(frame_buff = (unsigned char*)My_malloc(buf_siz)) ) {
            _err("Insufficent memory!\n");
            return SA_THREAD_RETVALUE(-1);
        }

        if(!got_frame) {
            if(pChn->req_iframe) {
                g_pReader->SeekKeyFrame(0, pChn->pRData);
                ts_f0 = ts0 = ts + 40;
                tick0 = tick - 40;
                pChn->req_iframe = 0;
                wait_iframe = 1;
                _info("request i-frame on %s\n", tname);
            }

            len = buf_siz;
            if((err = g_pReader->Read(&mt, &ts, frame_buff, &len, &flag, pChn->pRData))) {
                if(err == E_BUFFERTOOSMALL) {
                    buf_siz = len + 50*1024;
                    My_free(frame_buff);
                    frame_buff = NULL;
                    continue;
                }
                if(err == E_EOF) {
                    if(pChn->bSingleFileMode) {
                        TciSendPbEndOfEvent(pChn->handle);
                        break;
                    }

                    g_pReader->SeekKeyFrame(0, pChn->pRData);
                    if(pChn->handle) //playback
                    {
                        if(TIMESCALED(pChn))
                            pChn->t_pb_loc += (ts - ts0)/1000;
                        else {
                            pChn->t_pb_loc += (ts - ts0)/1000 + PBFILE_GAP;
                            pChn->timescaled = pChn->t_pb_loc >= _t_scaled_start - PBFILE_GAP/2;
                        }
                        TciSendPbTimelapseFlag(pChn->handle, pChn->timescaled?1:0);
                        ipc_send_pb_sync(pChn->handle, pChn->t_pb_loc, 0);
                        _info("playback: resync to %llu\n", pChn->t_pb_loc);
                    }
                    ts_f0 = ts0 = ts + 40;
                    tick0 = tick;
                    continue;
                }

                /* refer to errdefs.h for defination */
                printf("Read file encounter error: %d\n", err);
                break;
            }
            else {
                if(videoonly && MEDIATYPE_IS_AUDIO(mt)) continue;
                //if(TIMESCALED(pChn)) ts <<= TIMESCALE;
                ts += ts_f0;
                got_frame = 1;
            }
        }

        tick = SA_GetTickCount();

        if(TIMESCALED(pChn)) xrate = TIMESCALE;
        else
        if(xrate != pChn->pb_xrate) {
            xrate = pChn->pb_xrate;
            tick0 = tick;
            ts0 = ts;
        }

        //if(pChn->handle) printf("xrate:%d, tick:%x, tick0:%x, ts:%x, ts0:%x\n", xrate, tick, tick0, ts, ts0);
        if(  ts<ts0 || ( xrate>=0 && ((tick - tick0) >= ((ts - ts0)>>xrate)) ) || ( xrate<0 &&((tick-tick0) >= ((ts-ts0)<<-xrate)) )  )
        {
            TCMEDIA tm = (TCMEDIA)(mt & 0xffff);
            if(pChn->handle) {//playback
                if(xrate < 3 //4倍
                        || ( TCMEDIA_IS_VIDEO(tm) && ( 
                                ((tm == TCMEDIA_VIDEO_H264) && (frame_buff[4]&0x1f)>=5) ||
                                ((tm==TCMEDIA_VIDEO_H265)&&((frame_buff[4]&0x7e)>>1)<=34) 
                                ) )
                        )
                {
                    ipc_send_pb_frame(pChn->handle, mt, frame_buff, len, ts, TCMEDIA_IS_VIDEO(tm)?flag:0);
                    //_info("xrate=%d, ts=%d, flag=%d\n", xrate, ts, flag);
                    //printf("\r%c", cc[ind]); fflush(stdout);
                }
            }
            else if(pChn->stream >= 0) {//live
                //if(MEDIATYPE_IS_VIDEO(mt)) _info("xrate:%d, tick:%x, tick0:%x, ts:%x, ts0:%x\n", xrate, tick, tick0, ts, ts0);
                ipc_send_stream(pChn->channel, pChn->stream, mt, frame_buff, len, ts, TCMEDIA_IS_VIDEO(tm)?flag:0);
            }

            if(wait_iframe)
            {
                if(TCMEDIA_IS_VIDEO(tm) && flag)
                {
                    wait_iframe = 0;
                    _info("First I-Frame is sent for %s\n", tname);
                }
            }

            got_frame = 0;
            ind++; if(ind>=sizeof(cc)) ind=0;
        }
        else
            SA_Sleep(10);
    }

    g_pReader->EndReading(pChn->pRData);
    My_free(frame_buff);
    return SA_THREAD_RETVALUE(NULL);
}

//return: 0-ok; -1-failed
int LoadPic(const char *pic_dir, const char *path, char **ppBuff, int *pLen)
{
    _info("%s\n", path);
    char _path[128];
    if(pic_dir) sprintf(_path, "%s/%s", pic_dir, path);
    else strcpy(_path, path);
    SA_FILE *fp = fopen(_path, "rb");
    if(fp)
    {
        int fsize;
        SA_fseek(fp, 0, SEEK_END);
        fsize = SA_ftell(fp);
        SA_rewind(fp);

        if(*ppBuff) //caller allocate memory
        {
            if(*pLen < fsize)
            {
                fclose(fp);
                return -2;//BUFFER_IS_TOO_SMALL;
            }
            SA_fread(*ppBuff, 1, fsize, fp);
        }
        else //we allocate memory
        {
            char *buff = (char*)malloc(fsize);
            SA_fread(buff, 1, fsize, fp);
            *ppBuff = buff;
        }

        SA_fclose(fp);
        *pLen = fsize;
        return 0;
    }
    else
    {
        return -1;
    }
}

int GetPicByName(const char *fn, uint8_t **ppJpg, int *size)
{
    return LoadPic(g_strDataDir, fn, (char**)ppJpg, size);
}

int GetPic(int type, int index, uint8_t **ppJpg, int *size)
{
    const char *fn = NULL;
    if(type == GPT_THUMBNAIL)
        fn = GetFileRandom(index, &vThumbFiles);
    else if(type == GPT_AI_BD)
        fn = GetFileRandom(index, &vAiFiles);
    else if(type ==  GPT_MOTION)
        fn = GetFileRandom(index, &vMdFiles);
    else if(type == GPT_SOUND)
        fn = GetFileRandom(index, &vSdFiles);

    if(fn)
    {
        return LoadPic(g_strDataDir, fn, (char**)ppJpg, size);
    }
    return -1;
}

//---------------------------------------------------------------
char *data_dir = "./data";
char *ipc_server = NULL;

int IpcSimulatorGetShortOptions(char *opts, int size)
{
    return sprintf(opts, "d:S:");
}
void IpcSimulatorPrintOptionsUsage(int select)
{
    if(select == 0)
        printf(" [-d data_dir] [-S ip_of_ipc]");
    else
    {
        printf("-S ip_of_ipc: The IP of the ipc simulator server, which perform the task that a real hardward does(capture realtime video/audio, playback,...)\n");
        printf("data_dir: default ./data\n");
    }
}
int IpcSimulatorProcessOption(int opt, char *optarg)
{
    switch(opt)
    {
        case 'd':
            data_dir = optarg;
            break;
        case 'S':
            ipc_server = optarg;
            break;
        default:
            return -1;
    }
    return 1;
}

//需要在数据目录下存在以下文件
//1. 主码流：av00.v264/av10.v264
//2. 辅码流：av01.v264/av11.v264
//3. 缩略图 thumb*.jpg
//4. 事件抓图 sd*.jpg, md*.jpg
//5. 用于AI的图片ai*.jpg
int _n_vchannels = 1;
int IpcSimulatorStart(int n_chn)
{
    int err;
    char path[128];

    if(ipc_server)
    {
        const char *colon = strchr(ipc_server, ':');
        if(colon) {
            memset(ipc_addr, 0, sizeof(ipc_addr));
            strncpy(ipc_addr, ipc_server, colon - ipc_server);
            ipc_port = atoi(colon+1);
        }
        else
            strcpy(ipc_addr, ipc_server);
    }
    else {
        ipc_addr[0] = '\0';
    }

	g_pReader = GetDefaultReader(); //v264
    int i, j;
    for(i=0; i<MAX_VCHANNEL; i++)
    {
        _media_chs[i][0].stream = 0;
        _media_chs[i][1].stream = 1;
        _media_chs[i][0].handle = _media_chs[i][1].handle = NULL;
        _media_chs[i][0].state = _media_chs[i][1].state = 1;
        _media_chs[i][0].pb_xrate = _media_chs[i][1].pb_xrate = 0;
        _media_chs[i][0].channel = i;
        _media_chs[i][1].channel = i;
    }

    _n_vchannels = n_chn;
    for(i=0; i<n_chn; i++)
    {
        for(j=0; j<2; j++)
        {
#ifdef __JL_AC57__
            sprintf(path, "%s/xxxxxxxx_av%d%d.v264", data_dir, i, j);
#else
            sprintf(path, "%s/av%d%d.v264", data_dir, i, j);
#endif
            if((err = g_pReader->BeginReading(path, &_media_chs[i][j].pRData)) != 0)
            {
                _err("Can not open %s: %d\n", path, err);
            }
            else
            {
                 SA_ThreadCreate(_media_chs[i][j].thd, media_thread, &_media_chs[i][j], "media thead");
            }
        }
    }

    //memset(&pb_fi, 0, sizeof(pb_fi));
#ifdef __JL_AC57__
    sprintf(path, "%s/xxxxxxxx_pb.v264", data_dir);
#else
    sprintf(path, "%s/pb-%dch.v264", data_dir, _n_vchannels);
#endif
    g_pReader->Probe(path, &pb_fi);

    vThumbFiles.nFiles = 0; strcpy(vThumbFiles.prefix, "thumb");
    vAiFiles.nFiles = 0; strcpy(vAiFiles.prefix, "ai");
    vMdFiles.nFiles = 0;
    vSdFiles.nFiles = 0;

    /*建立.jpg文件列表*/
    strcpy(g_strDataDir, data_dir);
    SA_DIRSCAN scan;
    if( SA_ScanBegin_(scan, data_dir, "jpg") )
    {
        SA_DENTRY de;
        while(SA_ScanNext(scan, de))
        {
            int dlen = strlen(SA_DENAME(de));
            if(dlen > 5 && strcasecmp(SA_DENAME(de)+dlen-4, ".jpg") == 0)
            {
                if(strncmp(SA_DENAME(de), "thumb", 5) == 0)
                    FileListsAdd(&vThumbFiles, SA_DENAME(de));
                else if(strncmp(SA_DENAME(de), "sd", 2) == 0)
                    FileListsAdd(&vSdFiles, SA_DENAME(de));
                else if(strncmp(SA_DENAME(de), "md", 2) == 0)
                    FileListsAdd(&vMdFiles, SA_DENAME(de));
                else if(strncmp(SA_DENAME(de), "ai", 2) == 0)
                    FileListsAdd(&vAiFiles, SA_DENAME(de));
            }
        }
        SA_ScanEnd(scan);
    }

    return 0;
}

void IpcSimulatorStop()
{
    int i, j;
    for(i=0; i<MAX_VCHANNEL; i++)
        for(j=0; j<2; j++)
            _media_chs[i][j].state = 0;
    for(i=0; i<MAX_VCHANNEL; i++)
        for(j=0; j<2; j++)
            if(SA_HTHREAD_IS_VALID(_media_chs[i][j].thd)) SA_ThreadWaitUntilTerminate(_media_chs[i][j].thd);

    FreeFileLists(&vThumbFiles);
    FreeFileLists(&vAiFiles);
    FreeFileLists(&vMdFiles);
    FreeFileLists(&vSdFiles);
}

static int sock_ = -1;
struct sockaddr_in sai_;
int IpcSimulatorTalkback(TCMEDIA mt, const uint8_t *audio, int len)
{
    if(ipc_addr[0])
    {
        if(sock_ == -1)
        {
            sock_ = socket(AF_INET, SOCK_DGRAM, 0);
            memset(&sai_, 0, sizeof(sai_));
            sai_.sin_family = AF_INET;
            sai_.sin_addr.s_addr = inet_addr(ipc_addr);
            sai_.sin_port = htons(ipc_port);
        }
        sendto(sock_, audio, len, 0, (const struct sockaddr*)&sai_, sizeof(sai_));
    }
    return 0;
}

void IpcSimulatorSessionClose(p2phandle_t handle)
{
    struct media_channel *mc = (struct media_channel*) TciGetSessionUserData(handle);
    if(mc) {
        free(mc);
        TciSetSessionUserData(handle, NULL);
    }
}


int IpcSimulatorPbStart(p2phandle_t handle, const STimeDay *t, SA_BOOL bSingleFileMode)
{
    /*这里为了实现方便，停止并重新开始回放。实际不一定非得停止*/
    IpcSimulatorPbStop(handle);

    struct media_channel *mc = (struct media_channel*)My_calloc(sizeof(struct media_channel), 1);
    TciSetSessionUserData(handle, mc);

    int err;
    char path[256];
#ifdef __JL_AC57__
    sprintf(path, "%s/xxxxxxxx_pb.v264", g_strDataDir);
#else
    sprintf(path, "%s/pb-%dch.v264", g_strDataDir, _n_vchannels);
#endif
    if((err = g_pReader->BeginReading(path, &mc->pRData)) != 0)
    {
        _err("Can not open %s: %d\n", path, err);
        My_free(mc);
        return err;
    }
    else
    {
        time_t t_loc = TimeDay2T(t);
        //根据传入的时间查找文件并在文件中定位，返回实际定位到的时间.
        //这里总是返回到文件开始
        int unit = GetPbFileLen() + PBFILE_GAP;
        uint32_t tsDelta = 1000*(t_loc - (_t_evtlst_start + (t_loc - _t_evtlst_start)/unit*unit));
        if(tsDelta > GetPbFileLen()*1000) //in gap, jump to next file
            mc->t_pb_loc = _t_evtlst_start + (t_loc - _t_evtlst_start + unit - 1)/unit*unit;
        else {
            mc->ts0 = g_pReader->SeekKeyFrame(tsDelta, mc->pRData);
            mc->t_pb_loc = t_loc - (tsDelta - mc->ts0)/1000;
        }
        ipc_send_pb_sync(handle, mc->t_pb_loc, 1);  //实际时间同步
        _info("request %lld, first sync to %llu\n", t_loc, mc->t_pb_loc);

        mc->stream = -1; //not used
        mc->handle = handle;
        mc->state = 1;
        mc->timescaled = (t_loc >= _t_scaled_start); //缩时录影
        _warn("timescaled playback: %d\n", mc->timescaled);
        mc->pb_xrate = 0;
        mc->bSingleFileMode = bSingleFileMode;
        if(mc->timescaled) //通知app现在开始缩时回放
            TciSendPbTimelapseFlag(handle, 1);
        SA_ThreadCreate(mc->thd, media_thread, mc, "mediathd");
    }
    return 0;
}
int IpcSimulatorPbStop(p2phandle_t handle)
{
    struct media_channel *p = (struct media_channel*)TciGetSessionUserData(handle);
    if(p)
    {
        p->state = 0;
        SA_ThreadWaitUntilTerminate(p->thd);
        My_free(p);
        TciSetSessionUserData(handle, NULL);
    }

    return 0;
}
int IpcSimulatorPbPause(p2phandle_t handle)
{
    struct media_channel *p = (struct media_channel*)TciGetSessionUserData(handle);
    if(p && p->state)
        p->state = p->state==PLAYERSTATE_PAUSED;//?PLAYERSTATE_RUNNING:PLAYERSTATE_PAUSED;
    return 0;
}
int IpcSimulatorPbContinue(p2phandle_t handle)
{
    struct media_channel *p = (struct media_channel*)TciGetSessionUserData(handle);
    if(p && p->state)
        p->state = PLAYERSTATE_RUNNING;
    return 0;
}

//rate = 1,2,4,8, 内部传换为移位位数
int IpcSimulatorPbSetRate(p2phandle_t handle, int rate)
{
    struct media_channel *p = (struct media_channel*)TciGetSessionUserData(handle);
    if(p)
    {
        if(rate >= 8) p->pb_xrate = 3;
        else if(rate >= 4) p->pb_xrate = 2;
        else if(rate >= 2) p->pb_xrate = 1;
        else p->pb_xrate = 0;
    }
    return 0;
}

//demo的录像列表查询结果动态生成的，每次查询返回结果不一样。
//返回的录像开始于当前时间前一固定值，直到当前时间结束。
//内容包括9段事件录像，和一段缩时录像。
//这里把查询结果（录像起始时间 _t_evtlst_start, _t_scaled_start）保存起来, 以用于随后的回放
//因为是全局的，所以只支持一个用户查询和回放
time_t _t_evtlst_start, _t_scaled_start;

int IpcSimulatorGetEventList(p2phandle_t handle, const Tcis_ExListEventReq *req)
{
    Tcis_ExListEventResp *r = calloc(sizeof(Tcis_ExListEventResp) + 20*sizeof(SAvExEvent), 1);
    unsigned int nItem = 10, i, ia;
    int ret;

    r->num = nItem;
    r->index = 0;
    r->endflag = 0;
    r->count = 5;
    r->estype = 0;
    r->channel = req->channel;
    SAvExEvent *pItems = r->stExEvent;
    int tLen = GetPbFileLen();
    time_t tStart = SA_time(NULL)-(tLen+PBFILE_GAP)*nItem;
    _t_evtlst_start = tStart;
    for(i=ia=0; i<nItem; i++, ia++) {
        T2TimeDay(tStart, &pItems[ia].start_time);
        if(i == nItem - 1) {
            pItems[ia].file_len = tLen << TIMESCALE;
            pItems[ia].flags = AVE_F_TIMELAPSE;
            pItems[ia].event = 0;
            _t_scaled_start = tStart;
        }
        else {
            pItems[ia].file_len = tLen;
            pItems[ia].event = (i&1)==0?0:(1+(i>>1)%4); //refer to ec_cosnt.h ECEVENT
        }
        if(sizeof(time_t) == 8)
            _info("%d. start=%lld, len=%d\n", i, tStart, pItems[ia].file_len);
        else
            _info("%d. start=%d, len=%d\n", i, tStart, pItems[ia].file_len);
        tStart += (tLen + PBFILE_GAP);

        if(i==4) {
            ret = TciSendCmdResp(handle, TCI_CMD_LISTEVENT_RESP, (char *)r, sizeof(Tcis_ExListEventResp) + sizeof(SAvExEvent)*(5-1));
            ia = -1;
        }
        else if(i==nItem-1) {
            r->endflag = 1;
            ret = TciSendCmdResp(handle, TCI_CMD_LISTEVENT_RESP, (char *)r, sizeof(Tcis_ExListEventResp) + sizeof(SAvExEvent)*(5-1));
        }
    }

    free(r);
    return ret;
}

int IpcSimulatorReqIFrame(int channel, int stream)
{
    if(channel >= 0 && channel <= 3 && stream >= 0 && stream <= 1)
        _media_chs[channel][stream].req_iframe = 1;
    return 0;
}

int IpcSimulatorReadFile(ONFRAMECB cb, void *data)
{
    char path[128];
    READER *reader = GetDefaultReader();
    void *pRdd = NULL;
#ifdef __JL_AC57__
    sprintf(path, "%s/xxxxxxxx_pb.v264", data_dir);
#else
    sprintf(path, "%s/pb.v264", data_dir);
#endif
    if(reader->BeginReading(path, &pRdd) == 0)
    {
        uint32_t st, ts, len, flag;
        uint8_t *buff = (uint8_t*)My_malloc(300*1024);
        len = 300*1024;
        while(1) {
            len = 300*1024;
            if(reader->Read(&st, &ts, buff, &len, &flag, pRdd) != 0)
                break;
            if(cb(data, st, ts,  buff, len, flag) != 0)
                break;
        }
        reader->EndReading(pRdd);
        return 0;
    }
    return -1;
}

#if defined(__LINUX__) && defined(IMAGEFROMFILE)
#if 1
#include "loady.c"
int IpcSimulatorLoadY(unsigned char **ppY, int *width, int *height)
{
    extern char *qr_file;
    return LoadYFromImage(qr_file, ppY, width, height);
}
#else
#include "LoadBmp.c"
/* 以从bmp文件中读取来模拟从sensor获取Y数据 */
int YFromBmp(unsigned char *ppY, int *width, int *height)
{
    OSDIMAGE oi;
    if(oiLoadBitmap(&oi, "qrcode.bmp")) {
        if(!*ppY)
            *ppY = (uint8_t*)malloc(oi.width * oi.height);

        *width = oi.width;
        *height = oi.height;
        int row, col;
        for(row=0; row<oi.height; row++) {
            for(col=0; col<oi.width; col++) {
                COLORREF c = oiGetPixel(&oi, row, col);
                int y = 0.3*GetRValue(c) + 0.59*GetGValue(c) + 0.11*GetBValue(c);
                if(y < 0) y = 0;
                if(y > 255) y = 255;
                (*ppY)[row*oi.height+col] = y;
            }
        }
        oiFreeImage(&oi);

        return 0;
    }
    return -1;
}
int IpcSimulatorLoadY(unsigned char **ppY, int *width, int *height)
{
    return YFromBmp(ppY, width, height);
}
#endif
#else
int IpcSimulatorLoadY(unsigned char **ppY, int *width, int *height)
{
    if(!*ppY)
    {
        *ppY = (uint8_t*)malloc(1280*720);
        *width = 1280;
        *height = 720;
    }
    //fill Y-data into *ppBuff...
    return 0;
}
#endif

