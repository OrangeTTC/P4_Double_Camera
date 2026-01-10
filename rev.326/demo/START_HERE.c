/** \file START_HERE.c 
 *  \brief Linux下可以直接使用的应用程序框架代码.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <time.h>
#include <sys/time.h>
#include <getopt.h>

#include "TgCloudApi.h"  // <-- 唯一必须包含的头文件
#ifdef TG_PLAYBACK
#include "fplayer.h"     // 如果使用探鸽的回放库, 包含此文件，并把PlaybackSdc.c加到项目
#endif


#define CallSystem(s) printf("call: %s\n", s);
//#define _info(fmt, ...) do { fprintf(stdout, "[%s]", __FUNCTION__); fprintf(stdout, fmt, ##args); } while(0)
//#define _err(fmt, ...) do { fprintf(stderr, "[%s]", __FUNCTION__); fprintf(stderr, fmt, ##args); } while(0)
#define _info printf
#define _err printf
//-----------------------------------------
static char _cwd[128];
/* TODO: 应用需要保存设备是否注册的标志.
 * 示例代码里采一个文件registered.ini 是否存在来做标志,
 * 应用要改为自己的实现方式
 */

/*设置或清除本地注册标志*/
static int SetRegistered(int b)
{
    char path[128];
    sprintf(path, "%s/registered.ini", _cwd);
    if(b) {
        int fd = open(path, O_RDONLY|O_CREAT, 0666);
        if(fd > 0) close(fd);
        return fd >= 0;
    }
    else
        return remove(path);
}

/*返回本地保存的注册标志*/
int IsRegistered()
{
    return access("registered.ini", F_OK) == 0;
}
//------------ 以下是要注册到SDK的SDK内部事件回调函数 ------------------------

/* 设备能力级. 完整描述参见文档 */
static int get_device_feature(const char* key, char* buf, int bytes)
{
    return -1;
}

//这里的信息主要用于OTA
int get_info(TCIDEVICEINFO *info)
{
    memset(info, 0, sizeof(*info));
    strcpy(info->firmware_id, "company_plat_device_001"); //必需. 需要先向平台申请
    strcpy(info->vendor, "OEM");
    strcpy(info->firmware_ver, "01000208");  //版本码: 8个数字
    strcpy(info->model, "TG-IPC-001");		//产品型号
    return 0;
}

//AP模式下的初始密码, user 未使用
int on_apmode_login(const char *user, const char *key)
{
	_info("user:%s, key:%s\n", user, key);
    return 0;
}

//-----------------------------------------------------------
FILE *ota_down_fp = NULL;
char firmware_path[48];
int on_ota_download_start(const char *new_version, unsigned int size)
{
	//TODO: 应用在此停止录像、清除缓存等相关资源释放，确定下载文件保存路径
    sprintf(firmware_path, "%s/firmware.bin", _cwd);
	_info("new_version:%s, size:%d, save to: %s\n", new_version, size, firmware_path);

	ota_down_fp = fopen(firmware_path, "wb");
	if(!ota_down_fp)
	{
		perror("open ota_down file error: ");
		return -1;
	}
	else
		return 0;
}

int on_ota_download_data(const uint8_t *buff, int size)
{
	_info("size:%d\n", size);
	if(ota_down_fp)
	{
		fwrite(buff, 1, size, ota_down_fp);
	}
    return 0;
}

int on_ota_download_finished(int status)
{
	if(ota_down_fp) fclose(ota_down_fp);
	ota_down_fp = NULL;
	_info("status:%d\n", status);
	if(status == 0) //ok
	{
		_info("success!!\n");
		//.关闭看门狗；
		//关闭应用
        //TODO: 关闭应用, 在外部执行升级
        exit(0);
	}
	else //if(status == 1)
	{
		remove(firmware_path);
	}
    return 0;
}
//-----------------------------------------------------------
int on_status(int status, const void *pData,  int len)
{
	switch(status)
	{
		case STATUS_LOGON:
			_info("STATUS_LOGON\n");
            if(!IsRegistered())
                SetRegistered(1);
			break;
		case STATUS_LOGOFF:
			_info("STATUS_LOGOFF\n");
			break;
		case STATUS_DELETED:
			_info("STATUS_DELETED\n");
            SetRegistered(0);
            exit(0); //TODO: 复位重启
			break;
        case STATUS_STREAMING:
            _info("Num of clients in streaming: %d\n", (int)(long)pData);
            break;
        case STATUS_START_TELNETD: //系统提供远程telnet功能用于诊断设备。如果需要在这里开启telnet服务
            { //开始 telnetd 服务
                static int _telnetd_started = 0;
                if(!_telnetd_started) {
                    CallSystem("telnetd");
                    _telnetd_started = 1;
                }
            }
            break;

        case STATUS_TRANSFER_MONITOR: //发送监控，可用于动态调整码流
            if(len == sizeof(int)) {
                int used_percent = *((int*)pData);
                if(used_percent > 50) {
                    printf("%d%% sndbuf used\n", used_percent);
                }
            }
            break;
		default:
			;//_info("unkown status [%d]\n", status);
	}
    return 0;
}
//-------------------------------------------------------------------------
// 二维码获取Y图片的回调
int on_qrcode_start()
{
    return 0;
}
int on_get_y_data(uint8_t **ppYBuff, int *width, int *height)
{
    return -1;
}

void on_qrcode_end(uint8_t *pYBuff)
{
    _info("\n");
    if(pYBuff) free(pYBuff);
}
//-------------------------------------------------------------------------

int snapshot(int type, uint8_t **ppJpg, int *size) //??
{
    if(type == PIC_USE_THUMBNAIL || type == PIC_USE_AI_BD) {
        //获取 CIF 分辨率图片
        return -1;
    }
    else if(type == PIC_HIGH_RES) {
        return -1;
    }

    return -1;
}

int set_wifi(int is_switching, const char *ssid, const char *key)
{
    _info("is_switching:%d. ssid:%s, key:%s", is_switching, ssid, key);
    //TODO:
    //1. 如果 is_switching=0, 意味设备处在AP配网状态，先切到STA模式。
    //2. 配置wifi
    //3. 获取IP配置
    //4. 上述操作都成功后才返回0，否则返回非0

    return 0;
}

int tzoffset(const char *tzs)
{
    char *ptr;
    int o = strtol(tzs+3, &ptr, 10) * 60;
    if(*ptr == ':') {
        o += strtol(ptr, NULL, 10);
    }
    o *= 60;
    _info("tz=%s, offset=%d\n", tzs, o);
    return o;
}
int set_timezone(const char *tzs)
{
	_info("timezone: %s\n", tzs);
	char buff[16] = {0};
	if(strlen(tzs) < strlen("GMT-8")) return 0;

    //交换一下符号: 下发的采用windows下的表示习惯, 改成linux标准
    sprintf(buff, "%s\n", tzs);
	if(buff[3] == '-')buff[3] = '+';
	else if(buff[3] == '+')buff[3] = '-';

#ifdef __UCLIBC__
#define TZ_ETC_FILE "/etc/TZ"
	remove(TZ_ETC_FILE);
    FILE *fd = fopen(TZ_ETC_FILE, "wb");
    if(!fd) {
		perror("set timezone");
		return -1;
    }
	fwrite(buff, 1, strlen(buff), fd);
	fclose(fd);
#else
    setenv("TZ", buff, 1);
#endif
    tzset();

    return 0;
}

int set_time(time_t t)
{
	struct timeval tv;
	tv.tv_sec = t;
    tv.tv_usec = 0;
    settimeofday(&tv, NULL); 
    return 0;///return 0 for success, or -1 for failure
}

int on_talkback_start()
{
    _info("talkback start");
    return 0;
}

int talkback(TCMEDIA at, const uint8_t *audio, int len)
{
    printf(TCMEDIA_IS_AUDIO(at)?".":"#"); fflush(stdout);
    return 0;
}
void on_talkback_stop()
{
    _info("talkback stop");
}

int request_iframe_ex(int channel, int vstream)
{
    _info("Request I-Frame of stream %d:%d", channel, vstream);
    return 0;
}

void transfer_stat(const struct TransStatUser *_stat)
{
    //可以用这里的信息来动态调整码流
#if 0
    _info("%d:%d:%d:%s ==> Buffed:%d, Sent:%d, Thrown:%d, Total:%d, Interval:%d\n", 
            (int)_stat->id, (int)_stat->vchannel, (int)_stat->vstream, _stat->is_igop?"full":"psec",
            _stat->nBytesInBuff, _stat->nBytesSent, _stat->nBytesThrow, _stat->nBytesTotal, _stat->msStatInterval);
#endif
}

//采集日志的功能
int on_log(int action, char *path)
{
    switch(action)
    {
    //开启和关闭日志(如果有特殊日志需要开关，在此处理)
    case 0: printf("start long log\n"); break;
    case 1: printf("stop long log\n"); break;

    /* 上传日志到平台 */
    case 2: //if you have other file than /tmp/icam365.log, return its path
            strcpy(path, "/tmp/my.log");
            printf("return my private file: %s\n", path);
            break;

    /* AP 模式下返回日志给App, 由App上传云端 */
    case 102: //这里的文件合并到一起返回给app
            strcpy(path, "1.log;2.log");
            break;
    }
    return 0;
}

//-------------- p2p命令处理：_Handle_P2p_Cmd ---------------------
void switch_quality(int channel, int stream, const char *qstr)
{
    _info("Switch quality of stream:%d to qstr:%s\n", stream, qstr);
}

int Handle_P2p_Cmd(p2phandle_t handle, int cmd, const void *buf, int size)
{
    int PlaybackCmd(p2phandle_t handle, int type, const void *buf, int size);

	switch(cmd)
	{
        //使用探鸽的回放实现
    case TCI_CMD_LISTEVENT_REQ:
    case TCI_CMD_RECORD_PLAYCONTROL:
#ifdef TG_PLAYBACK
        PlaybackCmd(handle, cmd, buf, size);
#endif
        break;

    case TCI_CMD_SESSION_CLOSE: //p2p 异常断开时候, 应用可做相关处理, 如停止正在进行的SD回放
        _info("TCI_CMD_SESSION_CLOSE\n");
        break;

    default:
        TciSendCmdRespStatus(handle, cmd, TCI_E_UNSUPPORTED_CMD);
        printf("non-handle cmd 0x%X, len=%d: ", cmd, size);
	}

	return 0;
}


struct TciCB _tci_cb;
//g++版本低于4.7，不支持
//Type var = {
//  .member = xxx，
//  .member2 = yyy
//};
//这样的初始化语法, 所以下面在一个函数里手动初始化。
static void init_tcicb()
{
    _tci_cb.get_info = get_info;
    _tci_cb.get_feature = get_device_feature;
    //_tci_cb.get_state = get_device_state,
    //_tci_cb.on_apmode_login = on_apmode_login;

    _tci_cb.qrcode_start = on_qrcode_start;
    _tci_cb.qrcode_get_y_data = on_get_y_data;
    _tci_cb.qrcode_end = on_qrcode_end;

    _tci_cb.on_ota_download_start = on_ota_download_start;
    _tci_cb.on_ota_download_data = on_ota_download_data;
    _tci_cb.on_ota_download_finished = on_ota_download_finished;

    _tci_cb.on_talkback_start = on_talkback_start;
    _tci_cb.talkback = talkback;
    _tci_cb.on_talkback_stop = on_talkback_stop;

    _tci_cb.snapshot = snapshot;
    _tci_cb.set_wifi = set_wifi;
    _tci_cb.set_timezone = set_timezone;
    _tci_cb.set_time = set_time;
    _tci_cb.on_status = on_status;

    _tci_cb.request_iframe = NULL;
    _tci_cb.log = on_log;
    _tci_cb.request_iframe_ex = request_iframe_ex;
    _tci_cb.switch_quality = switch_quality;

    _tci_cb.trans_stat = transfer_stat;
};


void _printUsage()
{
    printf("Usage: demo -u UUID [-w] [-m MAXCONN]\n");
    printf("\t-u UUID      uuid string\n");
    printf("\t-w           wifi device\n");
    printf("\t-m MAXCONN   Set the maximum connections\n");
}
#define printUsage() do { _printUsage(); return 1; } while(0)

//TODO:
//在别的线程里调用 TciSendFrameEx() 发送音视和视频的各个码流
/*
void *media_thread(void *p)
{
    while(1) {
        //发送音频
        TciSendFrameEx(0, TCMEDIA_AUDIO_G711A, data, len,
            0 //默认采样8000/16/mono
            );
        //发送主码流
        TciSendFrameEx(0, 0, TCMEDIA_VIDEO_H264, data, len, timestamp, isKeyFrame);
        //发送辅码流
        TciSendFrameEx(0, 1, TCMEDIA_VIDEO_H264, data, len, timestamp, isKeyFrame);
    }
}
*/

#ifdef TG_PLAYBACK
static FILEITEM *GetFileList(time_t t_start, time_t end, /*out*/int *nItems)
{
    //TODO: 实现卡录像查找
    *nItems  = 0;
    return NULL;
}
void GetPathFromFileItem(/*out*/char *path, const FILEITEM *pItem)
{
    //TODO: 实现记录到文件路径映射
    sprintf(path, "/mnt/sdcard/%s.mp4", pItem->path);
}
#endif
//-----------------------------------------------------------

/*  几个环境变量可以用于调试:
 *
 *  EC_SERVER_=test
 *     用于选择测试开发环境. 系统开发新功能，在发布前调试会用到
 *
 *  EC_LOGLEVEL_=3|5
 *     设置SDK日志等级。默认为3(information). 开发调试设置为5(verbose)
 *
 */
int main(int argc, char *argv[])
{
    int ret;
    int opt, is_wifi=0;
    char short_opts[64] = "u:wm:";
    char *_uuid_ = NULL;

    //TODO: 选择flash上的一个可写目录作为sdk的工作目录
    getcwd(_cwd, sizeof(_cwd));
    _info("CWD: %s\n", _cwd);


    while((opt = getopt(argc, argv, short_opts)) >= 0)
    {
        switch(opt)
        {
        case 'u':
            _uuid_ = optarg;
            break;
        case 'w':
            is_wifi = 0;
            break;
        case 'm':
            TciSetMaxP2pClientsNum(atoi(optarg));
            break;
        default:
            printUsage();
        }
    }


    if(!_uuid_)
        printUsage();

    //TODO: 设备音视频系统的初始化
//===================================================================
    init_tcicb();
    TciSetCallback(&_tci_cb);          //注册sdk内部回调
    TciSetCmdHandler(Handle_P2p_Cmd);  //注册p2p命令回调

#ifdef TG_PLAYBACK
    PlayerSetCallbacks(GetFileList, GetPathFromFileItem);  //注册录像回放需要的回调
#endif

    ret = TciInit(_cwd, _uuid_);
    if(ret) {
        _err("TciInit retur %d\n", ret);
        return 1;
    }

    //TODO: 开启线程调用 TciSendFrameEx() 发送音视和视频的各个码流
    //pthread_create(&thd_id, NULL, media_thread, NULL);

    if(IsRegistered() && is_wifi) //未注册的wifi设备，启动Qrcode和AP模式配网
    {
        //TODO: 启动AP

        TciConfigWifi(GWM_QRCODE|GWM_AP); //在set_wifi()回调里配网
        _info("Got wifi configuration, let's go ....\n");
    }

    ret = TciStart(IsRegistered(), (1<<20));
    if(ret) return ret; //如果返回非0，意味着有不可恢复错


    while(1) sleep(100);


    _info("Stop tci service and cleanup...\n");
    TciStop();
    TciCleanup();

    return 0;
}
