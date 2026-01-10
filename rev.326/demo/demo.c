/** \file demo.c 
 *  \brief demo程序主文件
 */
#ifdef _REDIR_TIM64
#error "redirect to time64"
#endif

#include <ctype.h>
#ifdef __LITEOS__
//uart.h 里使用了c++关键字private 作成员变量名
#define private private_data
#endif

#include "TgCloudApi.h"  // <-- 唯一必须包含的头文件

#include "platforms.h"
#include "logfile.h"
#include "ipc_tool.h"
#include "ipc_simulator.h"

#ifdef CONFIG_SOCKET_ON_UART
#include "sock_wrapper.h"
#endif

#ifdef __JL_AC57__
#include "app_config.h"
#include "jl_paramf.c"
#endif
#if defined(__LINUX__) || defined(__LITEOS__)
#include <signal.h>
#endif

#include "tgJSON.h"

struct TciCB _tci_cb;
uint16_t _aFrameFlag = (AUDIO_SAMPLE_8K << 2)|(AUDIO_DATABITS_16 << 1)|AUDIO_CHANNEL_MONO;
#ifdef TG_SD_REC
char *sd_path = NULL;
#endif

#define CallSystem(s) printf("call: %s\n", s);
static int _qoe = 50; //电池电量
static int _charging = 0; //是否在充电
int _sdc_state = 1; //ok
//-----------------------------------------
static char _cwd[128];
static int Remove(const char* fn)
{
    char path[128];
    sprintf(path, "%s/%s", _cwd, fn);
    return SA_remove(path);
}
static int Touch(const char* fn)
{
    char path[128];
    sprintf(path, "%s/%s", _cwd, fn);
#ifdef __JL_AC57__
    SA_FILE *fp = SA_fopen(path, "w+");
    if(fp) SA_fclose(fp);
    return fp != NULL;
#else
    int fd = open(path, O_RDONLY|O_CREAT, 0666);
    if(fd > 0) close(fd);
    return fd > 0;
#endif
}
//------------ 以下是要注册到SDK的SDK内部事件回调函数 ------------------------

/* 设备能力级. 完整描述参见文档 */
int get_device_feature(const char* key, char* buf, int bytes)
{
    const char *val = IpctGetFeature(key);
    if(val) {
        strncpy(buf, val, bytes);
        return 0;
    }
#if 1
    else
        return -1;
#else //Example for feature. More details can be found in testcase.ini and document.
    {
        /* default value */
        //printf("%s, get %s\n", __FUNCTION__, key);
        if (strcmp(key, "SupportPTZ") == 0) {
            strncpy(buf, "Yes", bytes);
        }
        else if (strcmp(key, "AutoTracking") == 0) 
        {
            strncpy(buf, "Yes", bytes);
        }
        else if(strcmp(key, "DayNight") == 0)
        {
            strncpy(buf, "Yes", bytes);
        }
        else if (strcmp(key, "DoubleLight") == 0) {
            strncpy(buf, "Yes", bytes);
        }
        else if (strcmp(key, "Microphone") == 0) {
            strncpy(buf, "Yes", bytes);
        }
        else if (strcmp(key, "AlertSound") == 0) {
            strncpy(buf, "Yes", bytes);
        }
        else if(strcmp(key, "MD-Capabilities") == 0) {
            strncpy(buf, "Sensitivity", bytes);
        }
        else if(strcmp(key, "Cap-Defence") == 0) {
            strncpy(buf, "bundle", bytes);
        }
        else if(strcasecmp(key, "4G") == 0) {
            strcpy(buf, "No");
            //strcpy(buf, "iccid:8986031846206443846H");
        }
        else if(strcasecmp(key, "ExtInstructions") == 0) {
            strcpy(buf, "close-device");
        }
        else if(strcasecmp(key, "BatteryCam") == 0) {
            strcpy(buf, "No");
        }
        else if(strcasecmp(key, "RecordConf") == 0) {
            strcpy(buf, "Yes");
        }
        else if(strcasecmp(key, "DeviceType") == 0) {
            strcpy(buf, "IPC");
            //strcpy(buf, "DriveRec");
        }
        else {
            return -1;
        }
    }
	return 0;
#endif
}
/* 设备参数默认值 */
int get_device_state(const char* key, char* buf, int bytes)
{
    const char *val = IpctGetState(key);
    if(val) strncpy(buf, val, bytes);
    //缺省云存储视频通道和码流
    else if(strcasecmp(key, "CVideoQuality") == 0)
    {
        //"stream:channel"
        //stream: 0-main, 1-sub
        strcpy(buf, "0:0");
    }
    //缺省p2p视频通道和码流
    else if(strcasecmp(key, "streamquality") == 0)
    {
        //"stream:channel"
        //stream: 0-main, 1-sub
        strcpy(buf, "1:0");
    }
    //返回 MAC,  这个是必须的
    else if(strcasecmp(key, "mac") == 0)
    {
        strcpy(buf, "112233445566");
    }
    else
    {
        return -1;
    }

	return 0;
}

int get_info(TCIDEVICEINFO *info)
{
    const char *module_id = IpctGetSetting("module_id");
    strcpy(info->firmware_id, module_id?module_id:"company_plat_device_001"); //要先向平台申请
    strcpy(info->vendor, "OEM");
    strncpy(info->device_type, "IPC", sizeof(info->device_type)); 	//设备类型为IPC, 目前没有使用
    const char *ver = IpctGetSetting("version");
    strcpy(info->firmware_ver, ver?ver:"01000208");  //版本码: 8个数字
    const char *model = IpctGetSetting("model");
    strcpy(info->model, model?model:"TG-IPC-001");		//产品型号
    return 0;
}

//AP模式下的初始密码, user 未使用
int on_apmode_login(const char *user, const char *key)
{
	LogI("user:%s, key:%s\n", user, key);
    return 0;
}

//-----------------------------------------------------------
SA_FILE *ota_down_fp = NULL;
char firmware_path[48];
int on_ota_download_start(const char *new_version, unsigned int size)
{
    sprintf(firmware_path, "%s/firmware.bin", _cwd);
	LogI("new_version:%s, size:%d, save to: %s\n", new_version, size, firmware_path);
    if(SA_FileExisted(firmware_path)) {
        _err("firmware.bin already existed. abort OTA\n");
        return -1;
    }

	//应用在此停止录像、清除缓存等相关资源释放，如不需要可 return 0
	ota_down_fp = SA_fopen(firmware_path, "wb");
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
	LogI("size:%d\n", size);
	if(ota_down_fp)
	{
		SA_fwrite(buff, 1, size, ota_down_fp);
	}
    return 0;
}

int on_ota_download_finished(int status)
{
	if(ota_down_fp)SA_fclose(ota_down_fp);
	ota_down_fp = NULL;
	LogI("status:%d\n", status);
	if(status == 0) //ok
	{
		_ok("success!!\n");
		//.关闭看门狗；
#if defined(__LINUX__) || defined(__LITEOS__)
		//关闭应用
		kill(getpid(), SIGKILL); //关闭应用
#endif
	}
	else //if(status == 1)
	{
		SA_remove(firmware_path);
	}
    return 0;
}
//-----------------------------------------------------------
static int _ServerDefinedEventRecord(SDER *sder);
#ifdef __LINUX__
#include <sys/prctl.h>
void sig_handler(int sig)
{
    if(sig == SIGSEGV) {
        char name[20];
        prctl(PR_GET_NAME, name);
        _err("SIGSEGV in thread <%s>\n", name);
        exit(1);
    }
}
static char _cmdline[256];
#include <termios.h>
#include <sys/ioctl.h>
#endif
static void goto_idlestate()
{
    _info("Power down.\n");
#ifdef __LINUX__
    const char *getHiberationKey();
    const char *getHiberationUuid();
    int len = strlen(_cmdline);
    len += sprintf(_cmdline+strlen(_cmdline), " %s %s ", getHiberationUuid(), getHiberationKey());
    Ipv4Addr servers[3];
    int i, n_ip = TciGetWakeupServers(servers);
    for(i=0; i<n_ip; i++)
        len += sprintf(_cmdline + len, "%s:%d ", inet_ntoa(*((struct in_addr*)&servers[i].ip)), ntohs(servers[i].port));
    printf("call: %s\n", _cmdline);

#if 0 //test TciPrepareAuthString()
    {
        struct sockaddr_in sa;
        int sock = socket(AF_INET, SOCK_STREAM, 0);
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_addr.s_addr = servers[0].ip;
        sa.sin_port = servers[0].port;
        if(connect(sock, (struct sockaddr*)&sa, sizeof(sa)) == 0) {
            char randKey[64]; //dynamic session key
            int rlen, lenA;
            if( (rlen = recv(sock, randKey, sizeof(randKey), 0)) > 0) {
                randKey[rlen] = 0;
                /* auth 由主控计算并发给网络模块。在模块里通过前面的连接发送给心跳服务器 */
                const uint8_t *auth = TciPrepareAuthString(randKey, &lenA);
                send(sock, auth, lenA, 0);
            }
            sleep(1);
        }
        close(sock);
    }
#endif

    if( 1 ) { //(vfork()) == 0) {
        //cleanup resource ????

        char *argv[20], *tok = NULL, *ptr;
        int idx = 0;
        memset(argv, 0, sizeof(argv));
        while( (tok = strtok_r(tok?NULL:_cmdline, " ", &ptr)) )
            argv[idx++] = tok;
        argv[idx++] = NULL;
        execvp(argv[0], argv);
    }
    exit(0);
#endif
}

static int _net_down_ = 0;
static char *wk_reason = NULL;
int on_status(int status, const void *pData,  int len)
{
	switch(status)
	{
		case STATUS_LOGON:
			LogI("STATUS_LOGON\n");
            Touch("registered.ini");
			break;
		case STATUS_LOGOFF:
			LogI("STATUS_LOGOFF\n");
			break;
		case STATUS_DELETED:
			LogI("STATUS_DELETED\n");
            Remove("registered.ini");
            Remove("config.ini");
            Remove("config.dat");
#if defined(__LINUX__) || defined(__LITEOS__)
            kill(getpid(), SIGINT);
#endif
			//resetDevAndReboot();
			break;
        case STATUS_UPDATE_SERVICE:
            {
            	LogI("STATUS_UPDATE_SERVICE\n");
                TCISERVICEINFO *svc = (TCISERVICEINFO*)pData;
                printf("STATUS_UPDATE_SERVICE type: %d, will expiration at utc time %ld", svc->serviceType, svc->expiration);
                if(svc->serviceType == ECGS_TYPE_AI && svc->objects) {
                    const char *o = svc->objects;
                    printf(", supported objects: ");
                    while(*o) {
                        printf("%s ", o);
                        o += strlen(o) + 1;
                    }
                }
                printf("\n");
            }
            break;
        case STATUS_AP_CONNECT:
        	LogI("STATUS_AP_CONNECT\n");
        	break;
        case STATUS_STREAMING:
            LogI("Num of clients in streaming: %d\n", (int)(long)pData);
            break;
        case STATUS_START_TELNETD:
            {
                static int _telnetd_started = 0;
                if(!_telnetd_started)
                {
                    CallSystem("telnetd");
                    _telnetd_started = 1;
                }
            }
            break;
        case STATUS_SDER:
            return _ServerDefinedEventRecord((SDER*)pData);
        case STATUS_IDLE:
            if(_net_down_) {
                printf("Tell sdk to go to PM_NETDOWN mode\n");
                TciSetPowerMode(PM_NETDOWN);
                printf("Set Network Interface Sleeping...\n");
                return -1;
            }

            if(len) {
                TciSetWakeupReason(0, ECEVENT_USER_DEFINED, wk_reason, 50, 50);
                printf(">>>> STATUS_IDLE, query for sleepable ...\n");
                //return 0 to tell SDK: We are ready to sleep
                return 0;
            }
            else {
                printf(">>>> STATUD_IDLE, poweroff now ...");
                goto_idlestate();
            }
            break;
        case STATUS_AI:
            printf("<<%s>> is detected.\n", ((struct AiResult*)pData)->name);
            break;

        case STATUS_SWD_TIMEOUT:
            printf("soft watchdog for %s timeouted.\n", (const char*)pData);
            break;

        case STATUS_TRANSFER_MONITOR:
            if(len == sizeof(int)) {
                int used_percent = *((int*)pData);
                if(used_percent > 50) {
                    printf("%d%% sndbuf used\n", used_percent);
                }
            }
            break;
        case STATUS_WRITE_BACKSTORE:
            LogI("%s of write backstore\n", len?"start":"end");
            break;
		default:
			;//LogI("unkown status [%d]\n", status);
	}
    return 0;
}
//-------------------------------------------------------------------------
int on_qrcode_start()
{
    LogI("return 0");
    return 0;
}
int on_get_y_data(uint8_t **ppYBuff, int *width, int *height)
{
    if(IpcSimulatorLoadY(ppYBuff, width, height) != 0) {
        SA_Sleep(1000);
        return -1;
    }

    SA_Sleep(100);
    return 0;
}

void on_qrcode_end(uint8_t *pYBuff)
{
    LogI("");
    if(pYBuff) free(pYBuff);
}
//-------------------------------------------------------------------------

int snapshot(int type, uint8_t **ppJpg, int *size) //??
{
    if(type == PIC_USE_THUMBNAIL) {
        return GetPic(GPT_THUMBNAIL, -1, ppJpg, size);
    }
    else if(type == PIC_USE_AI_BD) {
        return GetPic(GPT_AI_BD, -1, ppJpg, size);
    }
    else if(type == PIC_HIGH_RES) {
        int GetPicByName(const char *fn, uint8_t **ppJpg, int *size);
        return GetPicByName("hires.jpg", ppJpg, size);
    }

    return 0;
}

int set_wifi(int is_switching, const char *ssid, const char *key)
{
    LogI("is_switching:%d. ssid:%s, key:%s", is_switching, ssid, key);
    //1. 如果 is_switching=0, 意味设备处在AP配网状态，先切到STA模式。
    //2. 配置wifi
    //3. 获取IP配置
    //4. 上述操作都成功后才返回0，否则返回非0
    char cmdline[256];
    sprintf(cmdline, "config_wifi.sh %s %s", ssid, key);
    CallSystem(cmdline);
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
	LogI("timezone: %s\n", tzs);
#ifdef __ALI_OS__
    _tg_timezone_ = tzoffset(tzs);
#elif defined(__LITEOS__)
    timezone = tzoffset(tzs);
#elif defined(__LINUX__)
	char buff[16] = {0};
	if(strlen(tzs) < strlen("GMT-8")) return 0;

    sprintf(buff, "%s\n", tzs);
	if(buff[3] == '-')buff[3] = '+';
	else if(buff[3] == '+')buff[3] = '-';

#ifdef __UCLIBC__
#define TZ_ETC_FILE "/etc/TZ"
	SA_remove(TZ_ETC_FILE);
    SA_FILE *fd = SA_fopen(TZ_ETC_FILE, "wb");
    if(!fd) {
		perror("set timezone");
		return -1;
    }
	SA_fwrite(buff, 1, strlen(buff), fd);
	SA_fclose(fd);
#else
    setenv("TZ", buff, 1);
#endif
    tzset();
#endif
    return 0;
}

int set_time(time_t time)
{
#if defined( __LINUX__ ) || defined(__LITEOS__) || defined(__ALI_OS__)
	struct timeval tv;
	tv.tv_sec = time;
    tv.tv_usec = 0;
    settimeofday(&tv, NULL); 

    printf("after set time, time=%d\n", (int)SA_time(NULL));

    return 0;///return 0 for success, or -1 for failure
#else
    return -1;
#endif
}

int on_talkback_start()
{
    LogI("talkback start");
    return 0;
}

FILE *_fpTalk;
int talkback(TCMEDIA at, const uint8_t *audio, int len)
{
#ifdef __LINUX__
    printf(TCMEDIA_IS_AUDIO(at)?".":"#"); fflush(stdout);
#endif
    if(TCMEDIA_IS_VIDEO(at)) {
#if 1
        if(!_fpTalk) {
            _fpTalk = fopen(
                    at==TCMEDIA_VIDEO_H264 ? "talk.h264" : 
                    at==TCMEDIA_VIDEO_H265 ? "talk.h265" :
                    at==TCMEDIA_VIDEO_MJPEG ? "talk.mjpeg" : "talk.unkown", 
                        "wb");
        }
        if(_fpTalk) fwrite(audio, 1, len,_fpTalk);
#endif
        _info_bin("talk len=%d: ", audio, 32, len);
    }
    else {
#if 1
        if(!_fpTalk) {
            _fpTalk = fopen("talk.g711a", "wb");
            if(_fpTalk) fwrite(audio, 1, len, _fpTalk);
            LogI("format:%d, length:%d", at, len);
        }
#endif
        return IpcSimulatorTalkback(at, audio, len);
    }
    return 0;
}
void on_talkback_stop()
{
    if(_fpTalk) { fclose(_fpTalk); _fpTalk = NULL; }
    LogI("talkback stop");
}

int request_iframe(int vstream)
{
    LogI("Request I-Frame of stream %d", vstream);
    IpcSimulatorReqIFrame(0, vstream);
    return 0;
}

int request_iframe_ex(int channel, int vstream)
{
    LogI("Request I-Frame of stream %d:%d", channel, vstream);
    IpcSimulatorReqIFrame(channel, vstream);

    //发送一个自定义消息，当然实际上要放到别的合适的地方
    TciSendRtMsg(NULL, RTM_USER, 1, 2, "msg on cmd chn", 15);
    TciSendLiveMessage(channel, vstream, RTM_USER, 1, 2, "message in video channel", 25);
    return 0;
}

void transfer_stat(const struct TransStatUser *_stat)
{
    _info("%d:%d:%d:%s ==> Buffed:%d, Sent:%d, Thrown:%d, Total:%d, Interval:%d\n", 
            (int)_stat->id, (int)_stat->vchannel, (int)_stat->vstream, _stat->is_igop?"full":"psec",
            _stat->nBytesInBuff, _stat->nBytesSent, _stat->nBytesThrow, _stat->nBytesTotal, _stat->msStatInterval);
}


int on_log(int action, char *path)
{
    switch(action)
    {
    case 0: printf("start long log\n"); break;
    case 1: printf("stop long log\n"); break;
    case 2: //if you have other file than /tmp/icam365.log, return its path
            strcpy(path, "/tmp/my.log");
            printf("return my private file: %s\n", path);
            break;

    case 102: //这里的文件合并到一起返回给app
            strcpy(path, "1.log;2.log");
            break;
    }
    return 0;
}

//-------------- p2p命令处理：_Handle_P2p_Cmd ---------------------
void switch_quality(int channel, int stream, const char *qstr)
{
    LogI("Switch quality of stream:%d to qstr:%s\n", stream, qstr);
}

static void printClockTime(const CLOCKTIME *c) { printf("%02d:%02d:%02d", c->hour, c->minute, c->second); }
static void printTimeRange(const TIMERANGE *r)
{
    printClockTime(&r->from); printf(" -- "); printClockTime(&r->to);
}
#include "cmd_handlers.c"

void ptz_reset_resp_task(void *data, int hint)
{
    if(hint == 0)
        TciSendCmdRespStatus((p2phandle_t)data, TCI_CMD_PTZ_LONG_COMMAND, 0);
}
void ptz_got_psp_task(void *data, int hint)
{
    if(hint == 0) {
        Tcis_SetPtzPosReq *req = (Tcis_SetPtzPosReq*)data;
        TciSendLiveMsg_ReachPsp(req->channel, req->psp_num);
    }
    else
        free(data);
}

//定时任务. 应用层别用这个接口，时间不准
typedef void (*TASKFUNC)(void *, int hint);
SA_BOOL ecQueueTaskWhich(int which, TASKFUNC func, void *data, int run_after, const char *name);

int _Handle_P2p_Cmd(p2phandle_t handle, int cmd, const void *buf, int size)
{
	switch(cmd)
	{
		case TCI_CMD_LISTEVENT_REQ:
		case TCI_CMD_RECORD_PLAYCONTROL:
		case TCI_CMD_GET_EXTERNAL_STORAGE_REQ:
        case TCI_CMD_FORMATEXTSTORAGE_REQ:
#ifdef TG_SD_REC
            if(sd_path)
                PlaybackCmd(handle, cmd, buf, size);
            else
                TciSendCmdRespStatus(handle, cmd, TCI_E_UNSUPPORTED_CMD);
#else
            IpcSimulatorSDCmd(handle, cmd, buf, size);
#endif
            break;
		case TCI_CMD_LISTWIFIAP_REQ:
		{
			printf("TCI_CMD_LISTWIFIAP_REQ\n");
			//TODO
			//获取wifi列表
			Tcis_ListWifiApResp resp;
            resp.number = 1;
            strcpy(resp.stWifiAp[0].ssid, "TG-2.4G");
            resp.stWifiAp[0].enctype = TCIC_WIFIAPENC_WPA2_PSK_TKIP;
            resp.stWifiAp[0].signal = 100;
            resp.stWifiAp[0].status = 0;
            resp.stWifiAp[0].mode =  1;
			printf("TCI_CMD_LISTWIFIAP_REQ n_ap: 1\n");
			TciSendCmdResp(handle, TCI_CMD_LISTWIFIAP_RESP, (char *)&resp, sizeof(resp));
		}
		break;
		case TCI_CMD_GET_VIDEOMODE_REQ: // 查询画面翻转模式
		{
			LogV("TCI_CMD_GET_VIDEOMODE_REQ\n");
			int MirrorMode = 0;
			Tcis_GetVideoModeReq* req = (Tcis_GetVideoModeReq*)buf;
			Tcis_GetVideoModeResp resp;
			memset(&resp, 0, sizeof(resp));
			//TODO
			MirrorMode = 3;
			resp.channel = req->channel;
			resp.mode = MirrorMode; //0正向，3旋转180°
			TciSendCmdResp(handle, TCI_CMD_GET_VIDEOMODE_RESP, (char *)&resp, sizeof(Tcis_GetVideoModeResp));
			return 0;
		}
		break;
		case TCI_CMD_SET_VIDEOMODE_REQ:
		{
			printf("TCI_CMD_SET_VIDEOMODE_REQ\n");
			Tcis_SetVideoModeReq* req = (Tcis_SetVideoModeReq*)buf;
			Tcis_SetEnvironmentResp resp;
			memset(&resp,0,sizeof(Tcis_SetEnvironmentResp));
			printf("req.channel = [%d], req.mode = [%d]\n",req->channel, req->mode);
			// TODO
			// 设置画面翻转模式
			resp.result = 0;
			TciSendCmdResp(handle, TCI_CMD_SET_VIDEOMODE_RESP, (char *)&resp, sizeof(Tcis_SetEnvironmentResp));			
		}
		break;
		case TCI_CMD_GET_ENVIRONMENT_REQ: // 查询工频
		{
			printf("TCI_CMD_GET_ENVIRONMENT_REQ\n");
			//Tcis_GetEnvironmentReq* req = (Tcis_GetEnvironmentReq*)buf;
			Tcis_GetEnvironmentResp resp;
			memset(&resp, 0, sizeof(resp));
			//TODO
			resp.mode = 0; //1-60Hz, 0-50Hz
			TciSendCmdResp(handle, TCI_CMD_GET_ENVIRONMENT_RESP, (char *)&resp, sizeof(resp));
			return 0;
		}
		break;
		case TCI_CMD_SET_ENVIRONMENT_REQ:
		{
			printf("TCI_CMD_SET_ENVIRONMENT_REQ\n");
			Tcis_SetEnvironmentReq* req = (Tcis_SetEnvironmentReq*)buf;
			printf("<----- Set Environment mode is [%d]--channel is [%d]--->\r\n", req->mode, req->channel);

			Tcis_SetEnvironmentResp resp;
			memset(&resp,0,sizeof(Tcis_SetEnvironmentResp));
			resp.channel = req->channel;
			resp.result = 0;
			TciSendCmdResp(handle, TCI_CMD_SET_ENVIRONMENT_RESP, (char *)&resp, sizeof(Tcis_SetEnvironmentResp));
			// TODO
			// 开发者实现， 设置电源频率
		}
		break;
		case TCI_CMD_GETWIFI_REQ:
		{
			SWifiAp resp;
			memset(&resp, 0x0, sizeof(resp));
			//TODO
			//获取设备当前wifi
            strcpy(resp.ssid, "test-ap");
            resp.signal = 75;
			printf("current ssid:%s, signal:%d\n", resp.ssid, resp.signal);
			TciSendCmdResp(handle, TCI_CMD_GETWIFI_RESP, (char *)&resp, sizeof(SWifiAp));
		}
		break;
        case TCI_CMD_GETRECORD_REQ:
        {
            printf("TCI_CMD_GETRECORD_REQ\n");
            Tcis_GetRecordResp resp;
			memset(&resp, 0, sizeof(resp));
			//TODO
			resp.recordType = 1;
            TciSendCmdResp(handle, TCI_CMD_GETRECORD_RESP, (char *)&resp, sizeof(Tcis_GetRecordResp));            
        }
        break;
		case TCI_CMD_SETRECORD_REQ:
		{
			printf("TCI_CMD_SETRECORD_REQ\n");
			Tcis_SetRecordReq * req = (Tcis_SetRecordReq*)buf;
			Tcis_SetRecordResp resp;
			/*0-不录像;1-报警录像;2-连续录像*/
			// TODO
			// 设置SD卡录像模式
			printf("recordType=%d, recordStream=%d, flags=%d\n",req->recordType, (int)req->recordStream, (int)req->flags);
			resp.result = 0;
			TciSendCmdResp(handle, TCI_CMD_SETRECORD_RESP, (char *)&resp, sizeof(Tcis_SetRecordResp));
		}
		break;
		case TCI_CMD_PTZ_SHORT_COMMAND:
		{
			printf("TCI_CMD_PTZ_SHORT_COMMAND\n");
			Tcis_PtzShortCmd *p = (Tcis_PtzShortCmd *)buf;
			// 云台短按
			LogI("channal:%d, x:%d, y:%d, z:%d, focus:%d\n", p->channel, p->space.x, p->space.y, p->space.zoom, p->focus);
		}
		break;
		case TCI_CMD_PTZ_LONG_COMMAND:
		{
			printf("TCI_CMD_PTZ_LONG_COMMAND\n");
			Tcis_PtzCmd *p = (Tcis_PtzCmd*)buf;

			printf("ptz control=%d, point=%d, speed=%d, channel=%d\n",p->control, p->point, p->speed, p->channel);
			// TODO
            switch(p->control)
            {
                extern uint16_t _active_track;
            case TCIC_MOTOR_RESET_POSITION:
                //不要阻塞。云台复位期间，用户可能执行别的操作。
                //demo里启一个定时任务，30"后发一个应答. 
                ecQueueTaskWhich(1, ptz_reset_resp_task, handle, 30000, NULL); 
                break;
            case TCIC_PTZ_AUTO_SCAN:
                _active_track = ACTIVE_TRACK_AUTO_SCAN;
                break;
            case TCIC_PTZ_CALL_TRACK:
                _active_track = p->point==0?ACTIVE_TRACK_DEFAULT:p->point;
                break;
            default:
                _active_track = 0;
            }
		}
		break;
        case TCI_CMD_SET_ENABLE_BT:
            {
                Tcis_SetEnableBtReq *req = (Tcis_SetEnableBtReq*)buf;
                _info("TCI_CMD_SET_ENABLE_BT: enabled=%d\n", req->enable);
                TciSendCmdRespStatus(handle, cmd, 0);
            }
        break;
        case TCI_CMD_GET_ENABLE_BT:
            {
                Tcis_GetEnableBtResp resp;
                memset(&resp, 0, sizeof(resp));
                resp.enable = 1;
                TciSendCmdResp(handle, cmd, (const char*)&resp, sizeof(resp));
            }
            break;
        case TCI_CMD_SET_AI:
            {
            Tcis_AiStatus aiStatus, *req = (Tcis_AiStatus*)buf;
            printf("TCI_CMD_SET_AI: ait_mask=0x%x, ai_flags=0x%x\n", req->ait_mask,req->ai_flags);
            memset(&aiStatus, 0, sizeof(aiStatus));
            IpctLoadSetting(TCI_CMD_SET_AI, &aiStatus, sizeof(aiStatus));
            aiStatus.ait_mask = 0xffffffff;
            aiStatus.ai_flags |= (req->ai_flags & req->ait_mask); //记录使能的功能位
            aiStatus.ai_flags &= ~(req->ai_flags ^ req->ait_mask); //清除禁用的功能位
            IpctSaveSetting(TCI_CMD_SET_AI, &aiStatus, sizeof(aiStatus));
            TciSendCmdRespStatus(handle, cmd, 0);
            }
            break;
        case TCI_CMD_GET_AI:
            {
                Tcis_AiStatus aiStatus;
                memset(&aiStatus, 0, sizeof(aiStatus));
                aiStatus.ait_mask = 0xffffffff; //假设支持所有AI类型
                aiStatus.ai_flags = 0xffffffff; //默认全部功能都打开
                IpctLoadSetting(TCI_CMD_SET_AI, &aiStatus, sizeof(aiStatus));
                TciSendCmdResp(handle, TCI_CMD_GET_AI, (const char *)&aiStatus, sizeof(aiStatus));
                printf("TCI_CMD_GET_AI: ait_mask=0x%x, ai_flags=0x%x\n", aiStatus.ait_mask, aiStatus.ai_flags);
            }
            break;

        case TCI_CMD_SET_PTZ_POS:
        {
            Tcis_SetPtzPosReq *req = (Tcis_SetPtzPosReq*)buf;
            printf("TCI_CMD_SET_PTZ_POS: channel=%d, psp_num=%d, x=%0.2f, y=%.2f, z=%.2f\n", 
                    req->channel, req->psp_num, req->pos.x, req->pos.y , req->pos.z);

            IpctSaveSetting((req->channel<<16)|TCI_CMD_SET_PTZ_POS, req, sizeof(*req));
            TciSendCmdRespStatus(handle, cmd, 0);

            if(req->psp_num != 0) {
                //30"后到达预置位, 发送一个实时流通知
                req = (Tcis_SetPtzPosReq*)malloc(sizeof(Tcis_SetPtzPosReq));
                memcpy(req, buf, sizeof(*req));
                ecQueueTaskWhich(1, ptz_got_psp_task, req, 30000, NULL);
            }
        }
        break;
        case TCI_CMD_GET_PTZ_POS:
            {
            Tcis_GetPtzPosResp resp;
            resp.pos.x = 0.4;
            resp.pos.y = -1.0;   //ignored
            resp.pos.z = 0.6;
            resp.channel = ((Tcis_GetPtzPosReq*)buf)->channel;
            resp.psp_num = 0;
            IpctLoadSetting((resp.channel<<16)|TCI_CMD_SET_PTZ_POS, &resp, sizeof(resp));
            _info("TCI_CMD_GET_PTZ_POS: chn=%d, %f:%f:%f\n", resp.channel, resp.pos.x, resp.pos.y, resp.pos.z);
            TciSendCmdResp(handle, cmd, (const char*)&resp, sizeof(resp));
            }
            break;


		case TCI_CMD_DEV_REBOOT_REQ:
		{
			printf("TCI_CMD_DEV_REBOOT_REQ\n");
			Tcis_DevRebootReq *req = (Tcis_DevRebootReq *)buf;
			Tcis_DevRebootResp resp;
			resp.result = 0;
			TciSendCmdResp(handle, TCI_CMD_DEV_REBOOT_RESP, (char *)&resp, sizeof(Tcis_DevRebootResp));
			// TODO
			// 重启设备
            exit(1);
		}
		break;
		case TCI_CMD_GET_DOUBLELIGHT_REQ:
		{
			printf("TCI_CMD_GET_DOUBLELIGHT_REQ\n");
			Tcis_GetDoubleLightResp resp;

			memset(&resp, 0, sizeof(resp));
			//TODO
			//resp.support = 2;
			printf("mode:%d, support:%d\n", resp.mode, resp.support);
			TciSendCmdResp(handle, TCI_CMD_GET_DOUBLELIGHT_RESP, (char *)&resp, sizeof(Tcis_GetDoubleLightResp));
		}
		break;
		case TCI_CMD_SET_DOUBLELIGHT_REQ:
		{
			printf("TCI_CMD_SET_DOUBLELIGHT_REQ\n");
			Tcis_SetDoubleLightReq *req = (Tcis_SetDoubleLightReq *)buf;
			Tcis_SetDoubleLightResp resp;

			printf("recvive double light mode:%d\n", req->mode);
			// TODO
			// 设置双光模式
			TciSendCmdResp(handle, TCI_CMD_SET_DOUBLELIGHT_RESP, (char *)&resp, sizeof(Tcis_SetDoubleLightResp));
		}
		break;
		case TCI_CMD_GET_MOTION_TRACKER_REQ:
		{
			LogV("TCI_CMD_GET_MOTION_TRACKER_REQ\n");
			Tcis_GetMotionTrackerReq *req = (Tcis_GetMotionTrackerReq *)buf;
			Tcis_GetMotionTrackerResp resp;
			memset(&resp, 0, sizeof(resp));
			//TODO
			resp.support = 1 ; resp.mode = 1;
			printf("MOTION_TRACKER respone support:%d, mode:%d\n", resp.support, resp.mode);
			TciSendCmdResp(handle, TCI_CMD_GET_MOTION_TRACKER_RESP, (char *)&resp, sizeof(resp));
		}
		break;
		case TCI_CMD_SET_MOTION_TRACKER_REQ:
		{
			printf("TCI_CMD_SET_MOTION_TRACKER_REQ\n");
			Tcis_SetMotionTrackerReq *req = (Tcis_SetMotionTrackerReq *)buf;
			Tcis_SetMotionTrackerResp resp;

			printf("recvive motion track mode:%d\n", req->mode);
			// TODO
			// 设置自动追踪模式
            memset(&resp, 0, sizeof(resp));
            resp.result = 0;
			TciSendCmdResp(handle, TCI_CMD_SET_MOTION_TRACKER_RESP, (char *)&resp, sizeof(Tcis_GetMotionTrackerResp));
		}
		break;
		case TCI_CMD_GET_MICROPHONE_REQ: //sdk 内部会拦截此命令
		    break;
		case TCI_CMD_SET_MICROPHONE_REQ:
			LogI("TCI_CMD_SET_MICROPHONE_REQ\n");
			LogI("status:%d\n", ((Tcis_SetMicroPhoneReq *)buf)->status); //req->status: //麦克风 0- 关, 1- 开
            TciSendCmdRespStatus(handle, cmd, 0);
		    break;
		case TCI_CMD_GET_BUZZER_REQ:
		{
			LogI("TCI_CMD_GET_BUZZER_REQ\n");
			Tcis_GetBuzzerResp resp;
			resp.status = 1; //蜂鸣器 status: 0- 关, 1- 开
			TciSendCmdResp(handle, TCI_CMD_GET_BUZZER_RESP, (char *)&resp, sizeof(resp));
		}
		break;
		case TCI_CMD_SET_BUZZER_REQ:
		{
			LogI("TCI_CMD_SET_BUZZER_REQ\n");
			Tcis_SetBuzzerReq *req = (Tcis_SetBuzzerReq *)buf;
			LogI("status:%d\n", req->status);
			Tcis_SetBuzzerResp resp;
			//req->status: 0- 关, 1- 开
			resp.result = 0;
			TciSendCmdResp(handle, TCI_CMD_SET_BUZZER_RESP, (char *)&resp, sizeof(resp));
		}
		break;
		//p2p 异常断开时候，应用可做相关处理
		case TCI_CMD_SESSION_CLOSE:
			//如停止正在进行的SD回放
			LogI("TCI_CMD_SESSION_CLOSE\n");
            IpcSimulatorSessionClose(handle);
            break;
        case TCI_CMD_SETMOTIONDETECT_REQ:
			LogI("TCI_CMD_SETMOTIONDETECT_REQ\n");
            set_motiondetect_handler(handle, (const Tcis_SetMotionDetectReq*)buf);
            break;
        case TCI_CMD_GETMOTIONDETECT_REQ:
			LogI("TCI_CMD_GETMOTIONDETECT_REQ\n");
            get_motiondetect_handler(handle);
            break;
        case TCI_CMD_GET_DEFENCE_REQ:
            LogI("TCI_CMD_GET_DEFENCE_REQ\n");
            get_defence_handler(handle, (Tcis_GetDefenceReq*)buf);
            break;
        case TCI_CMD_SET_DEFENCE_REQ:
        {
            Tcis_SetDefenceReq *req = (Tcis_SetDefenceReq*)buf;
            LogI("TCI_CMD_SET_DEFENCE_REQ: %d items\n", req->nItems);
            set_defence_handler(handle, req);
        }
        break;
        case TCI_CMD_SET_DEVICE_STATUS:
        {
            Tcis_SetDeviceStatusReq *req = (Tcis_SetDeviceStatusReq*)buf;
            LogI("TCI_CMD_SET_DEVICE_STATUS: %d\n", req->status);
            TciSendCmdRespStatus(handle, TCI_CMD_SET_DEVICE_STATUS, 0);
        }
        break;

        case TCI_CMD_GET_ALARMTONE_CAP:
            printf("TCI_CMD_GET_ALARMTONE_CAP\n"); {
                Tcis_GetAlarmToneCap_Resp resp;
                resp.nSamplePerSec = 8000;
                resp.nBitsPerSample = 16;
                resp.nChannels = 1;
                resp.nExpectedFileFormats = 1;
                resp.ExpectedFileFormats[0] = AF_FMT_WAV;
                resp.nSupportedAudioCodecs = 2;
                resp.SupportedAudioCodecs[0] = TCMEDIA_AUDIO_G711A;
                resp.SupportedAudioCodecs[1] = TCMEDIA_AUDIO_PCM;
                resp.idAlarmTone = 0; //init default
                IpctLoadSetting(TCI_CMD_SET_ALARMTONE, &resp.idAlarmTone, sizeof(unsigned int));
                TciSendCmdResp(handle, cmd, (char*)&resp, sizeof(resp));
            }
            break;
        case TCI_CMD_PLAY_ALARMTONE:
            printf("TCI_CMD_PLAY_ALARMTONE\n");
            //play the alarm-tone
            TciSendCmdRespStatus(handle, cmd, 0);
            break;
        case TCI_CMD_SET_ALARMTONE: //SET 命令保存或删除音频
            set_alarmtone(handle, (Tcis_SetAlarmTone_Req*)buf);
            break;
        case TCI_CMD_PLAY_AUDIO: {//见上面的TCI_CMD_SET_ALARMTON, PLAY命令直接播放不保存，忽略id
            Tcis_SetAlarmTone_Req *req = (Tcis_SetAlarmTone_Req*)buf;
            printf("TCI_CMD_PLAY_AUDIO, type=%d, af_fmt=%d, a_codec=%d\n", req->type, req->af_fmt, req->a_codec);
            TciSendCmdRespStatus(handle, cmd, 0); }
            break;
        case TCI_CMD_SET_HINTTONE:
            set_hinttone(handle, (Tcis_SetHintToneReq*)buf);
            break;
        case TCI_CMD_GET_HINTTONE:
            printf("TCI_CMD_GET_HINTTONE\n"); {
                unsigned int aa[2];
                memset(aa, 0, sizeof(aa));
                Tcis_GetHintToneReq *req = (Tcis_GetHintToneReq*)buf;
                Tcis_GetHintToneResp resp;
                IpctLoadSetting((TCI_CMD_SET_HINTTONE<<16)|req->ht_type, aa, sizeof(aa));
                resp.enabled = aa[0];
                resp.ht_type = req->ht_type;
                resp.id = aa[1];
                TciSendCmdResp(handle, cmd, (char*)&resp, sizeof(resp));
            }
            break;

        case TCI_CMD_SET_LED_STATUS:
            {
                Tcis_SetLedStatusReq *req = (Tcis_SetLedStatusReq*)buf;
                printf("TCI_CMD_SET_LED_STATUS, status = %d\n", req->status);
                IpctSaveSetting(TCI_CMD_SET_LED_STATUS,&req->status,sizeof(unsigned int));
                TciSendCmdRespStatus(handle, cmd, 0);
            }
            break;
        case TCI_CMD_GET_LED_STATUS:
            {
                printf("TCI_CMD_GET_LED_STATUS\n");
                Tcis_GetLedStatusResp resp;
                memset(&resp, 0, sizeof(resp));
                resp.status = 0; //default

                IpctLoadSetting(TCI_CMD_SET_LED_STATUS,&resp.status,sizeof(unsigned int));
                TciSendCmdResp(handle, cmd, (char *)&resp, sizeof(resp));
            }
        break;
        case TCI_CMD_GET_BATTERY_STATUS:
            {
                printf("TCI_CMD_GET_BATTERY_STATUS\n");
                Tcis_GetBatteryStatusResp resp;
                resp.batteryMode = _charging;  //0-放电，1-充电
                resp.batteryPower = _qoe; //0-100(%),-1(未知)
                resp.batteryLow = _qoe<20?1:0;
                TciSendCmdResp(handle, cmd, (char *)&resp, sizeof(resp));
            }
        break;
        case TCI_CMD_GET_WIFI_SIGNALLEVEL:
            {
                printf("TCI_CMD_GET_WIFI_SIGNALLEVEL\n");
                Tcis_GetWifiLevelResp resp;
                resp.activeNetIntf = 1;     //0-有线，1-WiFi，2-4G
                resp.signalLevel = 100;     //0-100(%),-1(未知)
                TciSendCmdResp(handle, cmd, (char*)&resp, sizeof(resp));
            }
        break;
        case TCI_CMD_GET_MAX_AWAKE_TIME:
            {
                Tcis_GetMaxAwakeTimeResp resp;
                memset(&resp, 0, sizeof(resp));
                resp.max_awake_time = 20;
                IpctLoadSetting(TCI_CMD_SET_MAX_AWAKE_TIME, &resp, sizeof(resp));
                TciSendCmdResp(handle, cmd, &resp, sizeof(resp));
            }
            break;
        case TCI_CMD_SET_MAX_AWAKE_TIME:
            {
                Tcis_SetMaxAwakeTimeReq *req = (Tcis_SetMaxAwakeTimeReq *)buf;
                printf("TCI_CMD_SET_MAX_AWAKE_TIME max time = %d\n", req->max_awake_time);
                IpctSaveSetting(TCI_CMD_SET_MAX_AWAKE_TIME, &req->max_awake_time, sizeof(int));
                TciSendCmdRespStatus(handle, cmd, 0);
            }
        break;
        case TCI_CMD_SET_CLOSE_PLAN:
            {
                Tcis_SetClosePlanReq *req = (Tcis_SetClosePlanReq *)buf;
                printf("TCI_CMD_SET_CLOSE_PLAN nItems = %d\n", req->nItems);
                int i;
                for(i = 0;i<req->nItems;i++)
                {
                    printf("plan[%d] from [%d:%d:%d] to [%d:%d:%d]\n", i, \
                            req->items[i].time_range.from.hour, req->items[i].time_range.from.minute, req->items[i].time_range.from.second,\
                            req->items[i].time_range.to.hour, req->items[i].time_range.to.minute, req->items[i].time_range.to.second);
                }
                IpctSaveSetting(TCI_CMD_SET_CLOSE_PLAN, req, sizeof(Tcis_SetClosePlanReq)+(req->nItems * sizeof(req->items)));
                TciSendCmdRespStatus(handle, cmd, 0);
            }
        break;
        case TCI_CMD_GET_CLOSE_PLAN:
            {
                printf("TCI_CMD_GET_CLOSE_PLAN\n");
                unsigned char buff[128];
                int rlen = IpctLoadSetting(TCI_CMD_SET_CLOSE_PLAN, buff, sizeof(buff));
                if(rlen > 0)
                    TciSendCmdResp(handle, cmd, buff, size);
                else {
                    Tcis_GetClosePlanResp resp;
                    memset(&resp, 0, sizeof(resp));
                    resp.nItems = 0;
                    TciSendCmdResp(handle, cmd, (char*)&resp, sizeof(resp));
                }
            }
        break;
        case TCI_CMD_SET_PRIMARY_VIEW:
            {
                Tcis_SetPrimaryViewReq *req = (Tcis_PrimaryView*)buf;
                LogI("TCI_CMD_SET_PRIMARY_VIEW: %d\n", req->channel);
                IpctSaveSetting(cmd, buf, size);
                TciSendCmdRespStatus(handle, cmd, 0);
                //画中画设备云存录全部通道的主码流，
                //引处不再需要设置!
                //TciSetCloudStream(req->channel, 0);
            }
            break;
        case TCI_CMD_GET_PRIMARY_VIEW:
            {
                Tcis_GetPrimaryViewResp resp;
                Tcis_GetPrimaryViewReq *req = (Tcis_GetPrimaryViewReq*)buf;
                resp.id = 0; resp.channel = 0; //default
                IpctLoadSetting(TCI_CMD_SET_PRIMARY_VIEW, (char*)&resp, sizeof(resp));
                LogI("TCI_CMD_GET_PRIMARY_VIEW: id in req:%d, channel in resp: %d\n", req->id, resp.channel);
                TciSendCmdResp(handle, cmd, (char*)&resp, sizeof(resp));
            }
            break;

            /* GET/SET 命令响应的简化写法： set时保存一下，get时取出来 */
#define _SETTER_(cmd, index, S, _action_, fmt, args...)  case cmd: { \
            S *req = (S*)buf; \
            _action_; \
            LogI(#cmd": "fmt"\n", args); \
            IpctSaveSetting(cmd|(index<<16), req, sizeof(S)); \
            TciSendCmdRespStatus(handle, cmd, 0); }\
            break

//请求为不定长结构
#define _SETTER2_(cmd, index, S, size, _action_, fmt, args...)  case cmd: { \
            S *req = (S*)buf; \
            _action_; \
            LogI(#cmd": "fmt"\n", args); \
            IpctSaveSetting(cmd|(index<<16), req, size); \
            TciSendCmdRespStatus(handle, cmd, 0); }\
            break

//SET 等于 GET-2
#define _GETDEF_(cmd, index, R, S, _init) case cmd: { \
            LogI(#cmd"\n"); \
            R *req = (R*)buf; \
            S resp = { }; memset(&resp, 0, sizeof(S)); _init; \
            IpctLoadSetting((cmd-2)|(index<<16), (char*)&resp, sizeof(resp)); \
            TciSendCmdResp(handle, cmd, &resp, sizeof(resp)); } \
            break

//SET 不等于 GET-2
#define _GETDEF3_(cmd, setcmd, index, R, S, _init) case cmd: { \
            LogI(#cmd"\n"); \
            R *req = (R*)buf; \
            S resp = { }; memset(&resp, 0, sizeof(S)); _init; \
            IpctLoadSetting((setcmd)|(index<<16), (char*)&resp, sizeof(resp)); \
            TciSendCmdResp(handle, cmd, &resp, sizeof(resp)); } \
            break

//除保存之外还有别的动作
#define _GETDEFex_(cmd, index, R, S, _init, _post) case cmd: { \
            LogI(#cmd"\n"); \
            R *req = (R*)buf; \
            S resp = { }; memset(&resp, 0, sizeof(S)); _init; \
            if(IpctLoadSetting((cmd-2)|(index<<16), (char*)&resp, sizeof(resp))) { _post; } \
            TciSendCmdResp(handle, cmd, &resp, sizeof(resp)); } \
            break

//Variable response length            
#define _GETDEF2_(cmd, index, R, S, S_size, _init, initLen) case cmd: { \
            LogI(#cmd"\n"); \
            R *req = (R*)buf; \
            S *resp = (S*)malloc(S_size); \
            int len = IpctLoadSetting((cmd-2)|(index<<16), (char*)resp, S_size); \
            if(len == 0) { _init; len=initLen; } \
            TciSendCmdResp(handle, cmd, resp, len); free(resp); } \
            break


        _SETTER_(TCI_CMD_SET_DAYNIGHT_REQ, 0, Tcis_SetDayNightReq, do{}while(0), "mode=%d", req->mode);
        _GETDEF_(TCI_CMD_GET_DAYNIGHT_REQ, 0, void, Tcis_GetDayNightResp, resp.support=2;resp.mode=2);

        _SETTER_(TCI_CMD_SET_MIC_LEVEL, 0, Tcis_SetMicLevelReq, do{}while(0), "sensitivity=%d", req->sensitivity);
        _GETDEF_(TCI_CMD_GET_MIC_LEVEL, 0, void, Tcis_GetMicLevelResp, resp.sensitivity=80);

        _SETTER_(TCI_CMD_SET_VOLUME, 0, Tcis_SetVolumeReq, do{}while(0),"flags=%d, volume=%d", req->flags, req->volume);
        _GETDEF_(TCI_CMD_GET_VOLUME, 0, void, Tcis_GetVolumeResp, resp.volume=90;resp.flags=1);

        _SETTER_(TCI_CMD_SET_ALARMLIGHT, 0, Tcis_SetAlarmLightStateReq, do{}while(0), "state=%d", req->state);
        _GETDEF_(TCI_CMD_GET_ALARMLIGHT, 0, void, Tcis_GetAlarmLightStateResp, resp.state=2);

        _SETTER_(TCI_CMD_SET_PIR, 0, Tcis_SetPirSensReq, do{}while(0), "sens:%d", req->sens);
        _GETDEF_(TCI_CMD_GET_PIR, 0, void, Tcis_GetPirSensResp, resp.sens=2);

        _SETTER_(TCI_CMD_SET_ENABLE_DORMANCY, 0, Tcis_DormancyState, do{}while(0), "enabled=%d", req->enable);
        _GETDEF_(TCI_CMD_GET_ENABLE_DORMANCY, 0, void, Tcis_DormancyState, resp.enable=1);

        _SETTER_(TCI_CMD_SET_TIMELAPSE_RECORD, 0, Tcis_SetTimelapseRecordModeReq, do{}while(0), "status=%d", req->status);
        _GETDEF_(TCI_CMD_GET_TIMELAPSE_RECORD, 0, void, Tcis_GetTimelapseRecordModeResp, resp.status=0);

        _SETTER_(TCI_CMD_SET_MDAREA_STATE, 0, Tcis_MdAreaState, do{}while(0), "state=%d", req->state);
        _GETDEF_(TCI_CMD_GET_MDAREA_STATE, 0, void, Tcis_GetMdAreaStateResp, resp.state=0);

        _SETTER_(TCI_CMD_SET_GSENSOR, req->scene, Tcis_SetGsensorReq, do{}while(0), "scene=%d,sens=%d", req->scene, req->sensitivity);
        _GETDEF_(TCI_CMD_GET_GSENSOR, req->scene, Tcis_GetGsensorReq, Tcis_GetGsensorResp, resp.scene=0/*req->scene*/;resp.sensitivity=2;_info("req->scene=%d;resp:scene=%d,sens=%d",req->scene,resp.scene,resp.sensitivity));

        _SETTER_(TCI_CMD_SET_SHOW_BOX, req->ai_type, Tcis_SetShowBoxReq, do{}while(0), "ai_type=%d,show=%d", req->ai_type, req->show_box);
        _GETDEF_(TCI_CMD_GET_SHOW_BOX, req->ai_type, Tcis_GetShowBoxReq, Tcis_GetShowBoxResp, resp.ai_type=req->ai_type;resp.show_box=0);

        _SETTER_(TCI_CMD_SET_EVENT_STATE, req->event, Tcis_SetEventStateReq, do{}while(0), "event=%d,enabled=%d", req->event, req->enabled);
        _GETDEF_(TCI_CMD_GET_EVENT_STATE, req->event, Tcis_GetEventStateReq, Tcis_GetEventStateResp, resp.event=req->event;resp.enabled=1);

        _SETTER_(TCI_CMD_SET_WATCHPOS, req->channel, Tcis_SetWatchPosReq, do{}while(0), "num=%d, idle_time=%d", req->num, req->idle_time);
        _GETDEF_(TCI_CMD_GET_WATCHPOS, req->channel, Tcis_GetWatchPosReq, Tcis_GetWatchPosResp, resp.channel=req->channel;resp.num=1;resp.idle_time=30);

#if 1
        _SETTER_(TCI_CMD_SET_TEMPERATURE_THRESHOLD, req->sensor_id, Tcis_SetTemperatureThresholdReq, do{}while(0), "lo:%d:%d, hi:%d:%d", req->lo_en,req->lo_threshold,req->hi_en,req->hi_threshold);
        _GETDEFex_(TCI_CMD_GET_TEMPERATURE_SETTING, req->sensor_id, Tcis_GetTemperatureSettingReq, Tcis_GetTemperatureSettingResp, 
                resp.sensor_id=req->sensor_id;resp.lo_en=1;resp.hi_en=1;resp.hi_limit=65000;resp.lo_limit=-20000;resp.lo_threshold=25000;resp.hi_threshold=55000,
                do{memmove(&resp.lo_en,&resp.lo_limit,16);resp.hi_limit=65000;resp.lo_limit=-20000;printf("hi_threshold=%d\n",resp.hi_threshold);}while(0)
                );

        _SETTER_(TCI_CMD_SET_HUMIDITY_THRESHOLD, req->sensor_id, Tcis_SetHumidityThresholdReq, do{}while(0), "lo:%d:%d, hi:%d:%d", req->lo_en,req->lo_threshold,req->hi_en,req->hi_threshold);
        _GETDEFex_(TCI_CMD_GET_HUMIDITY_SETTING, req->sensor_id, Tcis_GetHumiditySettingReq, Tcis_GetHumiditySettingResp, 
                resp.sensor_id=req->sensor_id;resp.lo_en=1;resp.hi_en=1;resp.hi_limit=850;resp.lo_limit=10;resp.lo_threshold=250;resp.hi_threshold=550,
                memmove(&resp.lo_en,&resp.lo_limit,16);resp.hi_limit=850;resp.lo_limit=10
                );
#endif
        _SETTER_(TCI_CMD_SET_ENABLE_CLOSEUP, 0, Tcis_EnableCloseup, do{}while(0), "channel=%d,enabled=%d", req->channel, req->enabled);
        _GETDEF3_(TCI_CMD_GET_ENABLE_CLOSEUP, TCI_CMD_SET_ENABLE_CLOSEUP, 0, Tcis_EnableCloseup, Tcis_EnableCloseup, resp.enabled=1);

        _SETTER_(TCI_CMD_SET_SITPOSE_SENS, 0, Tcis_SitPoseSens, do{}while(0), "mode=%d\n", req->mode);
        _GETDEF_(TCI_CMD_GET_SITPOSE_SENS, 0, void, Tcis_SitPoseSens, resp.mode=1);

        _SETTER_(TCI_CMD_SET_VOICE_PROMPT_STATUS, 0, Tcis_VoicePromptStatus, do{}while(0), "status=%d", req->status);
        _GETDEF_(TCI_CMD_GET_VOICE_PROMPT_STATUS, 0, void, Tcis_VoicePromptStatus, resp.status=1);

        _SETTER_(TCI_CMD_SET_PARKING_MONITOR, 0, Tcis_ParkingMonitorSwitch, do{}while(0), "enabled=%d", req->enabled);
        _GETDEF_(TCI_CMD_GET_PARKING_MONITOR, 0, void, Tcis_ParkingMonitorSwitch, resp.enabled=1);

        _SETTER2_(TCI_CMD_SET_TIMER_TASK, req->object, Tcis_TimerTask, size, print_timer_task(req), "", "");
        _GETDEF2_(TCI_CMD_GET_TIMER_TASK, req->object, Tcis_GetTimerTask, Tcis_TimerTask, 1024, resp->object=req->object;resp->nItems=0, sizeof(*resp));

        case TCI_CMD_GET_PSP:
            LogV("TCI_CMD_GET_PSP, flags=%d\n", ((Tcis_GetPresetPointsReq*)buf)->flags);
            get_psp_handler(handle, (Tcis_GetPresetPointsReq*)buf);
            break;
        case TCI_CMD_SET_PSP:
            LogV("TCI_CMD_SET_PSP\n");
            set_psp_handler(handle, (Tcis_SetPresetPointsReq*)buf);
            break;
#if 1
        case TCI_CMD_GET_PTZ_TRACK:
            LogD("TCI_CMD_GET_PTZ_TRACK: flags=0x%x\n", ((Tcis_GetPtzTrackReq*)buf)->flags);
            get_ptz_track_handler(handle, (Tcis_GetPtzTrackReq*)buf);
            break;
        case TCI_CMD_SET_PTZ_TRACK:
            LogD("TCI_CMD_SET_PTZ_TRACK\n");
            set_ptz_track_handler(handle, (Tcis_SetPtzTrackReq*)buf);
            break;
#endif
        case TCI_CMD_GET_OSD_REQ:
            get_osd_handler(handle);
            break;
        case TCI_CMD_SET_OSD_REQ:
            set_osd_handler(handle, (Tcis_SetOsdReq*)buf);
            break;

        _SETTER_(TCI_CMD_SET_IPCONFIG, 0, struct IPCONFIG, do{}while(0), "dhcp=%d, ip=%s, gw=%s, dns1=%s, dns2=%s", 
                req->bDhcpEnabled, req->ip, req->gateway, req->dns1, req->dns2);
        _GETDEF_(TCI_CMD_GET_IPCONFIG, 0, void, struct IPCONFIG, 
              strcpy(resp.intf,"eth0");resp.bDhcpEnabled=1;strcpy(resp.dns1,"8.8.8.8");strcpy(resp.dns2,"192.168.1.1");strcpy(resp.ip,"192.168.1.30");strcpy(resp.netmask,"255.255.255.0");strcpy(resp.gateway,"192.168.1.1"); );
 
        case TCI_CMD_SET_LIGHT:
            { Tcis_LightState t, *req = (Tcis_LightState*)buf;
            _info("TCI_CMD_SET_LIGHT: fMask:0x%x, on=%d, mode=%d, intensity=%d\n", req->fMask, req->on, req->mode, req->intensity);
            memset(&t, 0, sizeof(t));
            IpctLoadSetting(TCI_CMD_SET_LIGHT, &t, sizeof(t)); 
            if(req->fMask&1) t.on=req->on; 
            if(req->fMask&2) t.mode=req->mode;
            if(req->fMask & SETLIGHT_F_DELAYSHUT) t.delay_shutdown = req->delay_shutdown;
            if(req->fMask & SETLIGHT_F_INTENSITY) t.intensity = req->intensity;
            IpctSaveSetting(TCI_CMD_SET_LIGHT, req, sizeof(req));
            TciSendCmdRespStatus(handle, cmd, 0);
            }
            break;

        _GETDEF_(TCI_CMD_GET_LIGHT, 0, Tcis_GetLightReq, Tcis_LightState, resp.fMask=0x03;resp.on=1;resp.intensity=50);

        case TCI_CMD_ANSWERTOCALL:
            _info("TCI_CMD_ANSWERTOCALL, state=%d, more=%d\n", ((Tcis_AnswerToCall*)buf)->state, ((Tcis_AnswerToCall*)buf)->more);
            break;
        case TCI_CMD_GET_RUNTIME_STATE:
            if(((Tcis_GetRuntimeStateReq*)buf)->state_name == RT_STATE_RECORDING) {
                Tcis_RuntimeStateResp state;
                state.state_name = RT_STATE_RECORDING;
                state.uState.iState = 0;
                TciSendCmdResp(handle, cmd, &state, sizeof(state));
            }
            else
                TciSendCmdRespStatus(handle, cmd, TCI_E_INVALID_PARAM);
            break;
        case TCI_CMD_LOCATE_IN_PIC:
            _info("TCI_CMD_LOCATE_IN_PIC, channel:%d, x:%f, y:%f\n", ((Tcis_LocateInPic*)buf)->channel, ((Tcis_LocateInPic*)buf)->pos.x, ((Tcis_LocateInPic*)buf)->pos.y);
            break;

        case TCI_CMD_SET_PARKING_DET: {
            Tcis_ParkingDet *req = (Tcis_ParkingDet*)buf;
            _info("TCI_CMD_SET_PARKING_DET, flags=%d;sensitivity=%d,work_time=%d", req->flags, req->sensitivity, req->work_time);
            Tcis_ParkingDet v={0,3,1,12};
            IpctLoadSetting(TCI_CMD_SET_PARKING_DET|(req->id<<16),&v,sizeof(v));
            if(req->flags & PARKINGDET_F_SENS) v.sensitivity = req->sensitivity;
            if(req->flags & PARKINGDET_F_WORKTIME) v.work_time = req->work_time;
            IpctSaveSetting(cmd, (const char*)&v, sizeof(v));
            TciSendCmdRespStatus(handle, cmd, 0); }
            break;

        _GETDEF_(TCI_CMD_GET_PARKING_DET, req->id, Tcis_GetParkingDetReq, Tcis_ParkingDet,
                if(!(resp.flags=IpctGetInt("pd_flags")))resp.flags=3;resp.sensitivity=1;resp.work_time=12);

        case 0x9000: //自定义的命令: 0x9000 ~ 0xfffe
            {char resp[512];
                memset(resp, 'A', 511);
                resp[511] = 0;
            TciSendCmdResp(handle, cmd, resp, 512);
            }
            break;
        default:
            TciSendCmdRespStatus(handle, cmd, TCI_E_UNSUPPORTED_CMD);
			printf("non-handle cmd 0x%X, len=%d: ", cmd, size); {
                int i; for(i=0; i<size; i++)
                    printf("%02X ", ((unsigned char*)buf)[i]);
                printf("\n");
            }
	}

	return 0;
}

typedef struct {
    int val;
    char *name;
} ValName;
#define _D(v) { v, #v }

//p2p命令处理入口。注册到SDK
//demo里对大多数 SET 操作只是保存其内容，GET 操作取出之前的保存的内容。_
//Handle_P2p_Cmd()里的GET操作返回第一次SET操作前的默认值
int Handle_P2p_Cmd(p2phandle_t handle, int cmd, const void *buf, int size)
{
    const ValName _set[] =
    {
        _D(TCI_CMD_SETRECORD_REQ),
        _D(TCI_CMD_SETMOTIONDETECT_REQ),
        _D(TCI_CMD_SET_ENVIRONMENT_REQ),
        _D(TCI_CMD_SET_VIDEOMODE_REQ),
        _D(TCI_CMD_SET_DOUBLELIGHT_REQ),
        _D(TCI_CMD_SET_MOTION_TRACKER_REQ),
        _D(TCI_CMD_SET_BUZZER_REQ),
        _D(TCI_CMD_SET_ENABLE_BT),
    };

    const ValName _get[] =
    {
        _D(TCI_CMD_GETRECORD_REQ),
        _D(TCI_CMD_GETMOTIONDETECT_REQ),
        _D(TCI_CMD_GET_ENVIRONMENT_REQ),
        _D(TCI_CMD_GET_VIDEOMODE_REQ),
        _D(TCI_CMD_GET_DOUBLELIGHT_REQ),
        _D(TCI_CMD_GET_MOTION_TRACKER_REQ),
        _D(TCI_CMD_GET_BUZZER_REQ),
        _D(TCI_CMD_GET_ENABLE_BT),
    };

    LogI("cmd: 0x%x", cmd);
    int i;

    /* GET: 返回之前保存的配置（如果有的话） */
    for(i=0; i<sizeof(_get)/sizeof(ValName); i++)
    {
        if(_get[i].val == cmd)
        {
            char buff[1024];
            int slot = (cmd>0x8000)?cmd+2:cmd-2;
            LogI_append("(%s, setter=%x)", _get[i].name, slot);
            int len = IpctLoadSetting(slot, buff, sizeof(buff));
            if(len > 0) {
                TciSendCmdResp(handle, cmd+1, (const char*)buff, len);
                return 0;
            }
        }
    }

    _Handle_P2p_Cmd(handle, cmd, buf, size);

    /*SET: 保存到本地*/
    for(i=0; i<sizeof(_set)/sizeof(ValName); i++) {
        if(_set[i].val == cmd) {
            LogI_append("(%s)", _set[i].name);
            if(cmd == TCI_CMD_SET_DOUBLELIGHT_REQ) {
                Tcis_SetDoubleLightReq *req = (Tcis_SetDoubleLightReq*)buf;
                Tcis_GetDoubleLightResp resp = { 0, 3, req->mode };
                IpctSaveSetting(cmd, (const char*)&resp, sizeof(resp));
            }
            else if(cmd == TCI_CMD_SET_MOTION_TRACKER_REQ) {
                Tcis_SetMotionTrackerReq *req = (Tcis_SetMotionTrackerReq*)buf;
                Tcis_GetMotionTrackerResp resp = { 0, 1, req->mode };
                IpctSaveSetting(cmd, (const char*)&resp, sizeof(resp));
            }
            else
                IpctSaveSetting(cmd, (const char*)buf, size);

            break;
        }
    }
    LogI_nl();
    return 0;
}


//g++版本低于4.7，不支持 .member = xxx 这样的初始化方式 -- song
static void init_tcicb()
{
    _tci_cb.get_info = get_info;
    _tci_cb.get_feature = get_device_feature;
    _tci_cb.get_state = get_device_state,
    _tci_cb.on_apmode_login = on_apmode_login;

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

    _tci_cb.request_iframe = request_iframe;
    _tci_cb.log = on_log;
    _tci_cb.request_iframe_ex = request_iframe_ex;
    _tci_cb.switch_quality = switch_quality;

    //_tci_cb.trans_stat = transfer_stat;
};

/* IPC 取得实时流后调用接口将数据给cloud SDK */
void ipc_send_stream(int channel, int stream, TCMEDIA tm, const uint8_t *pFrame, int length, uint32_t ts, int isKeyFrame)
{
    int err;
    if(TCMEDIA_IS_AUDIO(tm) && ((_aFrameFlag >> 2) & 0x03) == AUDIO_SAMPLE_16K) {
        uint8_t *f = (uint8_t*)malloc(length*2);
        int i;
        for(i=0; i<length; i++)
            f[2*i] = f[2*i+1] = pFrame[i];
        err = TciSendFrameEx(channel, stream, tm, f, 2*length, ts, _aFrameFlag);
        free(f);
    }
    else
        err = TciSendFrameEx(channel, stream, tm, pFrame, length, ts, 0);
    if(err) {
        _err("TciSendFrame failed. channel:%d, media:%d\n", stream, tm);
    }
}

/*回放时IPC从文件中读取帧然后发送*/
void ipc_send_pb_frame(p2phandle_t handle, int id_mt, const uint8_t *frame, int length, uint32_t ts, int isKeyFrame)
{
    int err;
    if(TCMEDIA_IS_AUDIO(id_mt&0xff) && ((_aFrameFlag >> 2) & 0x03) == AUDIO_SAMPLE_16K) {
        uint8_t *f = (uint8_t*)malloc(length*2);
        int i;
        for(i=0; i<length; i++)
            f[2*i] = f[2*i+1] = frame[i];
        err = TciSendPbFrame(handle, id_mt, f, 2*length, ts, _aFrameFlag);
        free(f);
    }
    else
        err = TciSendPbFrame(handle, id_mt, frame, length, ts, isKeyFrame);
    if(err < 0) 
    {
        _err("TciSendPbFrame failed:%d. id_mt:0x%08x, len:%d\n", err, id_mt, length);
    }
}

//这个是模拟GPS的线程: 生成并发送gps信息
static int run_repord_gps;
SA_THREAD_RETTYPE thread_RepordGpsInfo(void *p)
{
    const char *pos0 = IpctGetSetting("gps0");

    double longitude = 114.0636,latitude = 22.6633;
    //double longitude = 0.0636,latitude = 45.6633; //France

    if(pos0) {
        char *s = strdup(pos0);
        char *t = strtok(s, ", \r\n");
        longitude = atof(t);
        if( (t = strtok(NULL, ", \r\n")) )
            latitude = atof(t);
        free(s);
    }

    time_t time_now = SA_time(NULL);
    int cnt = 0;
    while(run_repord_gps)
    {
        if(SA_time(NULL) - time_now >= 5)
        {
            cnt++;
            time_now = SA_time(NULL);
            srand(time_now);
            if(cnt >= 0 && cnt <= 60)
                longitude += 0.001*(rand()%RAND_MAX)/RAND_MAX;
            else if(cnt > 60 && cnt <= 120)
                latitude += 0.001*(rand()%RAND_MAX)/RAND_MAX;
            else if(cnt > 120 && cnt <= 180)
                longitude -= 0.001*(rand()%RAND_MAX)/RAND_MAX;
            else if(cnt > 180 && cnt <= 240)
                latitude -= 0.001*(rand()%RAND_MAX)/RAND_MAX;
            else if(cnt > 240 && cnt <= 480)
                continue;
            else
                cnt = 0;
            TciReportGpsInfo(SA_time(NULL), longitude, latitude, 60, 180, 2);
        }
        SA_Sleep(1000*1);
    }
    RET_THREAD(NULL);
}


void _printUsage()
{
    printf("Usage: demo {-u UUID | -T TESTMODE} [-r REGMODE] [-t] [-g] [-v N] [-c] [-m MAXCONN]"
#ifdef TG_SD_REC
            " [-s SD_PATH]"
#endif
            " [-C [-p port]]");
    IpcSimulatorPrintOptionsUsage(0);
    printf("对低功耗设备, 还支持 [--early-event tag] [--early-cache N]\n");
    printf("\n");
    printf("REGMODE:\n");
    printf("\t0:  wifi\n");
    printf("\t1   wifi. reboot before TciStart()\n");
    printf("\t2:  already registered\n");
    printf("-t    test server\n");
    printf("-g    report gps position\n");
    printf("-v N  log level\n");
    printf("-c    output transfer statistics\n");
    printf("TESTMODE:\n");
    printf("\t1   Mode 1. Get p2p id from server, then test via p2p.\n\t\tIf has key file, p2p id is  from remote server, otherwise, local server\n");
    printf("\t2   Mode 2. By local CTP\n");
    printf("-m MAXCONN     Set the maximum connections\n");
    printf("\t1   mode 1: If has key file, remote test mode, otherwise, local testmode\n");
#ifdef TG_SD_REC
    printf("-s SD_PATH     sd-card path for recording. no default\n");
#endif
    printf("-C    Receive command from network\n");
    printf("-p port  The port to receive command. default is 4321\n");
    IpcSimulatorPrintOptionsUsage(1);
    printf("--only-ai        Only report AI event\n");
    printf("--early-event EVENT   Send an event very early, 模拟在TciStart()前上报事件\n");
    printf("\tEVENT    Can be call|body|pir|md\n");
    printf("--early-cache N  模拟数据在网络启动前(注册)前缓存. 该值为缓存的秒数\n");
    printf("--query-for-ota[=3rd_module_id:version_id]   查询升级包。如果带参数，查询第3方升级包\n");
    printf("\t3rd_module_id  第3方包的moudle id\n");
    printf("\tversion_id     第3方包的版本码\n");
    printf("--event-rec-len N  事件云录像长度。仅对低功耗设备有效\n");
    printf("\tN  -1,10,20,30\n");
}
#define printUsage() do { _printUsage(); return 1; } while(0)


//查找 .key 文件。key文件用于纯4G设备的连网测试。
//没有有线和wifi的设备无法通过局域网连网测试，只好走p2p。
//这是基础SDK之外的功能，需要时再与我们联系
int find_key(char *out)
{
#ifdef __JL_AC57__
    return 0;
#else
    int ret = 0;
    DIR *dir = opendir(".");
    struct dirent *de;
    while( (de = readdir(dir)) ) {
        char *ext;
        if( (ext = strstr(de->d_name, ".key")) && ext == de->d_name + strlen(de->d_name) - 4 ) {
            struct stat _stat;
            if(stat(de->d_name, &_stat) == 0 && (_stat.st_mode & S_IFREG)) {
                ret = 1;
                strcpy(out, de->d_name);
                break;
            }
        }
    }
    closedir(dir);
    return ret;
#endif
}

/*-----------------------------------------行车记录仪补录实现示例-------------------------------------------------------*/
//断电补录。从录像文件中读数据并发送给sdk
int _udu_put_frame(void *handle, uint32_t mt, uint32_t ts, uint8_t *frame, int length, int isKey)
{
    int err;
    if(TCMEDIA_IS_AUDIO(mt&0xff) && (_aFrameFlag>>2)==AUDIO_SAMPLE_16K) {
        /* 模拟16000 采样数据 */
        uint8_t *f = (uint8_t*)malloc(length*2);
        int i;
        for(i=0; i<length; i++)
            f[2*i] = f[2*i+1] = frame[i];
        err = TciUduPutFrame(handle, mt, ts, f, 2*length, _aFrameFlag);
        free(f);
        return err;
    }
    else
        err = TciUduPutFrame(handle, mt, ts, frame, length, isKey);
    return err;
}

/*用户定义补录*/
int _UserDefinedReport(ECEVENT e)
{
    time_t tHappen = SA_time(NULL) - 300;
    time_t tRecordStart = tHappen - 2; //预录?
    char *pic_data = NULL;
    int pic_len = 0;

    if(e != ECEVENT_PARK) //<-- 设备检查不了停车事件
        GetPic(GPT_MOTION, -1, &pic_data, &pic_len);
    TciSetEvent2(e, tHappen, pic_data, pic_len);

    void *handle = TciUduBegin((const char*)e, tRecordStart);
    if(pic_data) My_free(pic_data);
    if(handle)
    {
        IpcSimulatorReadFile(_udu_put_frame, handle);
        TciUduEnd(handle);
        return 0;
    }
    return -1;
}

/*平台通知的补录*/
int _ServerDefinedEventRecord(SDER *sder)
{
    char *pic_data = NULL;
    int pic_len = 0;

    if(sder->need_image)
        GetPic(GPT_MOTION, -1, &pic_data, &pic_len);

    void *handle = TciUduBegin2(sder->event, sder->t_start, pic_data, pic_len);
    if(pic_data) My_free(pic_data);
    if(handle)
    {
        IpcSimulatorReadFile(_udu_put_frame, handle);
        TciUduEnd(handle);
        return 0;
    }
    return -1;
}

/*-------------------------------- 变焦(双目)设备的处理逻辑  ---------------------------------------*/
//  
//变焦(双目)设备能力
struct ZoomCap {
    int has_twoeyes;
    int zoom_lvl1, zoom_lvl2;
    int total_steps;
} _zcap = { 0, 1, 1, 1 }; //default:no zoom
//解析Cap-Zoom 能力。真实设备自己知道配置，不必使用此处的解析
void parseZoomCap(char *s)
{
    _zcap.has_twoeyes = 0;
    _zcap.zoom_lvl1 = _zcap.zoom_lvl2 = _zcap.total_steps = 1; //default: no zoom

    if(s) {
        char *ss = strdup(s);
        char *tok = strtok(ss, ";");
        while(tok) {
            if(strcmp(tok, "2-lens") == 0)
                _zcap.has_twoeyes = 1;
            else if(strncmp(ss, "times:", 5) == 0) {
                if(strcmp(ss+6, "unkown") == 0)
                    _zcap.total_steps = -1;
                else {
                    if( (tok = strtok(ss+6, " ,")) ) {
                        if( (_zcap.zoom_lvl1 = atoi(tok)) < 1) _zcap.zoom_lvl1 = 1;
                        if( (tok = strtok(NULL, " ,")) ) {
                            if( (_zcap.zoom_lvl2 = atoi(tok)) < 1 ) _zcap.zoom_lvl2 = 1;
                            if( (tok = strtok(NULL, " ,")) )
                                _zcap.total_steps = atoi(tok);
                        }
                    }
                    if(_zcap.total_steps == 0) _zcap.zoom_lvl1 * _zcap.zoom_lvl2;
                }
            }
            tok = strtok(NULL, ";");
        }
        free(ss);
    }
}
//-----------------------------------------------------------
char *_uuid_ = NULL;
char *qr_file = "qrcode.jpg";

#ifdef TG_MFGR_TOOL
#include "ipcam.h"
int ctpWriteToFile(const char *path, const void *content, int length)
{
    _info("target=%s, length=%d\n", path, length);
    if(strcmp(path, "/config/uuid") == 0) {
        //{content} is uuid, save it
        char *tmp = (char*)malloc(length+1);
        memcpy(tmp, content, length);
        tmp[length] = '\0';
        _uuid_ = tmp;
    }
    else if(strcmp(path, "/config/hwcfg") == 0) {
        //{content} is configuration
    }
    else if(strcmp(path, "/tmp/firmware.bin") == 0) {
        //upgrad...
    }
    //... save or process the content
    return 0;
}
int ctpExecCommand(const char *cmd, int len, struct CmdRes *res)
{
    _info("execute: %s\n", cmd);
    if(strncmp(cmd, "get_config_uuid", 15) == 0) { //获取本机uuid
        if(0) { //如果已经烧号
            res->status = 0;  //有id号，返回0
            res->len = sprintf(res->buff, "%s", "1B0XXXXXXXX"); //返回id号
        }
        else {
            res->status = -1;  //无id号，返回非0
            res->buff[0] = '\0';
            res->len = 0;
        }
        return 0;
    }
    else
        return -1;
}
#include "mfgrutil.h"
int my_cmd1_handler(LPCLIENT pclt, REQUESTOPTIONS *popt/*ignored*/, char *body)
{
    CtpSendOk(pclt);
    return 0;
}
int my_colors_handler(LPCLIENT pclt, REQUESTOPTIONS *popt/*ignored*/, char *body)
{
    if(strcmp(body, "red") == 0) {
        //.... do something ok...
        CtpSendOk(pclt);
    }
    else if(strcmp(body, "blue") == 0) {
        // ... something wrong ...
        CtpSendErrorWithReason(pclt, 901, "We have something wrong");
    }
    else if(strcmp(body, "green") == 0) {
        CtpSendAck(pclt, "I'm here!", 9);
    }
    else
        return 400;
    return 0;
}
#endif

#ifdef TG_SD_REC
#include "tgrec.h"
#endif

/* demo程序接收用户输入的命令。
 * 系统没有或不方便使用控制台，只能选择从网络接收。 */
static int sock_stdin = -1;
static int con_port = 4321;
char *_Sim_input_net(char *line, int size) //从网络接收命令输入
{
    struct sockaddr_in sa;
    if(sock_stdin < 0) {
        sock_stdin = socket(AF_INET, SOCK_DGRAM, 0);
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_addr.s_addr = INADDR_ANY;
        sa.sin_port = htons(con_port);
        if(bind(sock_stdin, (struct sockaddr*)&sa, sizeof(sa)) < 0)
            _err("bind to port %d failed\n", con_port);
        else
            _info("****** INPUT FROM NETWORK ******\n");
    }
    int sa_len = sizeof(sa);
    int rlen = recvfrom(sock_stdin, line, size, 0, &sa, &sa_len);
    if(rlen > 0) {
        if(rlen == size) line[rlen-1] = 0;
        else line[rlen] = 0;
        printf("**************cmd: %s ************\n", line);
        return line;
    }
    return NULL;
}
#if defined(__LITEOS__) || defined(__LINUX__)
#include <getopt.h>
char *_Sim_input_con(char *buf, int size) { return SA_fgets(buf, size, stdin); } //控制台输入
#else
#define _Sim_input_con _Sim_input_net
#include "getopt.h"
#endif

void printCommands()
{
    printf("------------------------ COMMANDS LIST  -----------------------\n");
    printf("?              -       this command list\n");
    printf("snd            -       sound event\n");
    printf("bd             -       body detected\n");
    printf("spdup          -       speed up\n");
    printf("spdwn          -       speed down\n");
    printf("call           -       doorbell/call/...\n");
    printf("call0          -       cancel doorbell/call/...\n");
    printf("stay           -       sb. stays at the door\n");
    printf("pass           -       sb. passes the door\n");
    printf("snapshot       -       snapshot\n");
    printf("templo TEMP    -       temperature low\n");
    printf("temphi TEMP    -       temperature high\n");
    printf("     TEMP              temperature. example: 32.5C, or 78.4F\n");
    printf("humhi HUMIDITY   -     humidity high\n");
    printf("humlo HUMIDITY   -     humidity low\n");
    printf("     HUMIDITY          humidity. 0~100\n"); 
    printf("cry            -       sb. cries\n");
    printf("x:XXXX [{json}]  -     User defined event, can having a json string for extra data\n");
    printf("enable|disable {upload|bs}\n");
    printf("     upload            enable or disable uploading for backstore\n");
    printf("     bs                enable or disable backstore\n");
    printf("md             -       motion detected\n");
    printf("ai-XXX         -       send picture ai-XXX.jpg to ai server\n");
    printf("ai             -       list supported ai-XXX\n");
    printf("gps|gps0       -       start/stop report GPS info\n");
    printf("bat Q,L,C      -       report battery status\n");
    printf("qoe Q,C        -       set local battery state\n");
    printf("       Q       -       quality of electricity(0~100)\n");
    printf("       L       -       0|1: power low ?\n");
    printf("       C       -       0|1: is charging?\n");
    printf("pm allon|netdown|sleepable   -  set power mode\n");
    printf("gosleep        -       force to shutdown\n");
    printf("sdc err|ok|{state}     -       set SD card state\n");
    printf("sdc {total} {free}     -       set SD card capacity and free space\n");
    printf("rec|nrec       -       set recording/non-recording flag\n");
    printf("net wifi|sim|nosim  -  set connection-way of a 4G device\n");
    printf("setoff|park    -       setoff/parking for drive-recorder\n");
    printf("q              -       quit\n");
    printf("--------------------- END OF COMMANDS LIST  ------------------\n");
}

static time_t _t_pir;
int sendEvent(ECEVENT et, const char *tag, const char *evt_data, time_t t, SA_BOOL lazy_pic)
{
    char *buff = NULL;
    int pic_len = 0;

    if(lazy_pic || GetPic(et==ECEVENT_SOUND?GPT_SOUND:GPT_MOTION, -1, &buff, &pic_len) == 0) {
        EVENTPARAM param;
        memset(&param, 0, sizeof(param));
        param.cbSize = sizeof(param);
        param.event = et;
        if(et == ECEVENT_USER_DEFINED)
            param.x_event_name = strncmp(tag, "ai:", 3)==0?tag+3:tag;
        if(lazy_pic)
            param.evtp_flags = EPF_SNAPSHOT_ON_NEED;
        else {
            param.jpg_pic = buff?buff:NULL;
            param.pic_len = pic_len;
            param.evtp_flags = 1;
        }
        param.status = 1;
        param.tHappen = t;
        if(et == ECEVENT_TEMPERATURE_H || et == ECEVENT_TEMPERATURE_L || et == ECEVENT_HUMIDITY_H || et == ECEVENT_HUMIDITY_L) {
            char more[128], *ptr;
            char *tok = strtok_r(NULL, " \r\n", &ptr);
            if(tok) {
                if(et==ECEVENT_TEMPERATURE_H||et==ECEVENT_TEMPERATURE_L) {
                    int c = tok[strlen(tok)-1];
                    MKEVTDATA_Temperatur((c=='F'||c=='f')?TEMP_F:TEMP_C, atof(tok), more, sizeof(more));
                }
                else
                    MKEVTDATA_Humidity(atoi(tok), more, sizeof(more));
                param.evt_data = more;
            }
        }
        else if(evt_data)
            param.evt_data = evt_data;
        else
            param.evt_data = "{\"ext\":\"1234\"}"; //可以传递事件相关的数据

        if(et == ECEVENT_HUMAN_BODY && _t_pir) {
            param.evtToReplace = ECEVENT_PIR;
            param.tPrevEvent = _t_pir;
            param.tHappen = _t_pir;
            _t_pir = 0;
        }
        TciSetEventEx(&param);
    }
    return 0;
}

void upload_log(const char *log_file)
{
    char *url = NULL;
    char uuid[40];
    sprintf(uuid, "%s", _uuid_);
    int ret = TgQueryUploadReq(uuid, "model-XXXXX", &url);
    if(ret == 0 && url) {
        char target[64];
        ret = TgPostLogFile(url, uuid, log_file, 8000);
        if(ret != 0)
            _err("TgPostLogFile: post log %s failed with error: %d\n", log_file, ret);
        else
            _info("TgPostLogFile: post log of %s ok\n", uuid);

        static char log_mem[] = "This is the log in memory";
        ret = TgPostLogMem(url, uuid, log_mem, sizeof(log_mem)-1, "mem.log", 8000);
        if(ret != 0)
            _err("TgPostLogMem: Post mem failed with error: %d\n", ret);
        else
            _info("TgPostLogMem: posst log of %s ok\n", uuid);
        free(url);
    }
    else {
        if(ret == 0)
            printf("Should enable to upload log in the console website with uuid: %s\n", uuid);
        else
            _err("TgQueryUploadReq: ret=%d\n", ret);
    }
}
void log_cb(const char *s, int len)
{
#if 0
    write(1, "sdk log_cb:", 10);
    write(1, s, len);
    write(1, "\n", 1);
#endif
}

//-----------------------------------------
// 扩展ai事件支持
static tgJSON *_jHwAi;
void loadHwAi()
{
    char buff[200];
    if(get_device_feature("Cap-AI", buff, sizeof(buff)) == 0) {
        tgJSON *j = tgJSON_Parse(buff);
        tgJSON *jhwai = tgJSON_GetObjectItem(j, "hw_ai");
        if(jhwai) _jHwAi = tgJSON_DetachItemViaPointer(j, jhwai);
        tgJSON_Delete(j);
    }
}
int isExtendedAiEvent(const char *evt_name)
{
    if(_jHwAi) {
        int i;
        for(i=0; i<tgJSON_GetArraySize(_jHwAi); i++) {
            tgJSON *ji = tgJSON_GetArrayItem(_jHwAi, i);
            if(strcmp(tgJSON_GetObjectItem(ji, "type")->valuestring, evt_name) == 0)
                return 1;
        }
    }
    return 0;
}
//-----------------------------------------
#if defined(__LINUX__) || defined(__ALI_OS__)
int main(int argc, char *argv[])
#else
int demo_test(int argc, char **argv)
#endif
{
    int ret;
    int opt, reg_mode=-1, test_mode=0;
    int start_gps = 0;
    char short_opts[64] = "u:r:tgv:cT:m:q:Cp:Z:"
#ifdef TG_SD_REC
        "s:"
#endif
        ;
    char *(*get_input)(char *, int size);
    const char *option;
    char *p2p_info = NULL;
    struct option longopts[] = {
        { "only-ai", no_argument, 0, 1 },
        { "early-event", required_argument, 0, 2 },
        { "early-cache", required_argument, 0, 3 },
        { "query-for-ota", optional_argument, 0, 4 },
        { "event-rec-len", required_argument, 0, 5 },
        { NULL, 0, 0, 0 }
    };
    int opt_idx = 0;
    int log_lvl = -1, test_env = 0;
    char * early_event = NULL;  //模拟在TciStart()前上报事件
    int early_cache = 0;  //模拟数据在网络启动前(注册)前缓存. 该值为缓存的秒数
    int query_for_ota = 0;
    char *module_id_3rd = NULL;
    int ud_evt_rec_len = -1;

    printf("**** tg_demo: build at %s %s ****\n\n", __DATE__, __TIME__);
    LogfSetCallback(log_cb);
#ifdef __LITEOS__
    strcpy(_cwd, "/mnt");
    extern int resolver_strategy;
    resolver_strategy = 0; //0:normal dns; 1:http dns first
#elif defined(__ALI_OS__)
    strcpy(_cwd, "/mnt/sdcard");
#elif defined(__JL_AC57__)
    sprintf(_cwd, "FLASH:0"); //sprintf(_cwd, "%s", CONFIG_STORAGE_PATH"/C");   //实际要指向flash
#elif defined(__LINUX__)
    getcwd(_cwd, sizeof(_cwd));
    LogI("CWD: %s\n", _cwd);

    //用于模拟调用休眠唤醒程序 hiberate
    int i; for(i=0; i<argc; i++) {
        strcat(_cmdline, argv[i]);
        strcat(_cmdline, " ");
    }
    setenv("CMDLINE", _cmdline, 1);
    strcpy(_cmdline, argv[0]);
    char *slash = strrchr(_cmdline, '/');
    if(slash) strcpy(slash+1, "hiberate");
    else strcpy(_cmdline, "hiberate");
#endif


    get_input = _Sim_input_con;
#if defined(__LITEOS__) || defined(__JL_AC57__) || defined(__LINUX__) || defined(__ALI_OS__)
    if( (option = IpctGetSetting("input_from_net")) && atoi(option) > 0 )
        get_input = _Sim_input_net;
#endif
#ifdef __LINUX__
        signal(SIGCHLD, SIG_IGN);
        signal(SIGSEGV, sig_handler);
#endif

    IpcLoadConfig(_cwd);
    LoadSettings(); //setting in cmd_handlers.c

    if( (option = IpctGetSetting("loglevel")) )
        log_lvl = atoi(option);
    if( (option = IpctGetSetting("test_server")) )
        test_env = atoi(option);
    if( (option = IpctGetSetting("secure_oss")) ) {
        extern int secure_oss;
        secure_oss = atoi(option); //secure_oss仅供测试，勿改
    }
    _uuid_ = IpctGetSetting("uuid");

    //opt = 1.5*1024*1024; TciSetSysOption(TCOPT_MAX_DATAFILE_SIZE, &opt);

#ifndef __ALI_OS__ //alios not support getopt()
    IpcSimulatorGetShortOptions(short_opts + strlen(short_opts), 32);
    while((opt = getopt_long(argc, argv, short_opts, longopts, &opt_idx)) >= 0)
    {
        switch(opt)
        {
        case 1:
            opt = 1; TciSetSysOption(TCOPT_ONLY_REPORT_AI_EVENT, &opt);
            break;
        case 2:
            early_event = optarg;
            break;
        case 3:
            early_cache = atoi(optarg);
            break;
        case 4:
            query_for_ota = 1;
            module_id_3rd = optarg;
            break;
        case 5:
            ud_evt_rec_len = atoi(optarg);
            break;
        case 'u':
            _uuid_ = optarg;
            break;
        case 'r':
            reg_mode = atoi(optarg);
            break;
        case 0: //long options
            break;
        case 't':
            test_env = 1;
            break;
        case 'T':
            test_mode = atoi(optarg);
            break;
        case 'v':
            LogfSetLevel(atoi(optarg));
            break;
        case 'g':
            start_gps = 1;
            break;
        case 'c':
            _tci_cb.trans_stat = transfer_stat;
            break;
        case 'C':
            get_input = _Sim_input_net;
            break;
        case 'p':
            con_port = atoi(optarg);
            break;

        case 'm':
            TciSetMaxP2pClientsNum(atoi(optarg));
            break;
#ifdef TG_SD_REC
        case 's':
            sd_path = optarg;
            break;
#endif
        case 'q':
            qr_file = optarg;
            break;
        case 'Z':
            p2p_info = optarg;
            break;
        default:
            if(IpcSimulatorProcessOption(opt, optarg) <= 0)
                printUsage();
        }
    }
#else
    static char data_path[] = "/mnt/sdcard/data";
    IpcSimulatorProcessOption('d', data_path);
#endif


    //Test_set_osd();
    //Test_get_osd();
    //Test_set_psp();
    //Test_get_psp();
    //Test_set_track_bypos();
    //Test_get_track();
    //parse_defence_cap();
    //Test_set_defence();
    //Test_get_defence();

    if(!_uuid_)
        if(!test_mode) printUsage();
    if(test_mode) _uuid_ = NULL;


    if(log_lvl >= 0)
        LogfSetLevel(log_lvl); //修改日志等级。sdk内部功能，申明在logfile.h。固件可以使用
    if(test_env)
        TciSelectEnvironment(test_env); //选择测试环境


#if !defined(__PLATFORM_x64__) && !defined(__PLATFORM_x86__)
    option = IpctGetSetting("log");
    if(option) {
        int log_to_console = atoi(option);
        static char log_path[] = "/tmp/icam365.log";
        TciSetLogOption(log_to_console, log_path, 512<<10);
    }
#endif

#ifdef CONFIG_SOCKET_ON_UART
    if(UnStart() == 0) {
        if(UnProbe() == 0) {
            if(WrapSocketStart() != 0)
                _err("WrapSocketStart Failed!\n");
        }
        else 
            _err("Detect dongle failed !\n");
    }
    else 
        _err("Setup uart failed!\n");
#endif

    /* 
     * 这里才真正开始sdk的初始化 
     */
    init_tcicb();
    TciSetCallback(&_tci_cb);
    TciSetCmdHandler(Handle_P2p_Cmd);
    const char *hint = IpctGetSetting("buffer_hint");
    if(hint && atoi(hint)>=0)
        TciSetBackStore(".", hint?atoi(hint):BUFFERHINT_DEFAULT);//BUFFERHINT_DEFAULT//BUFFERHINT_SMALLEST

#ifdef __JL_AC57__
    struct paramf_ops _jl_paramf_ops;
    TciSetParamFileOps(&_jl_paramf_ops);
#endif


//===================================================================

    //TciInit(_cwd, _uuid_);
    ret = TciInit(_cwd, NULL);  //改用在 TciStart2() 里传uuid, 这里的uuid传NULL
    if(ret)
    {
        LogE("TciInit retur %d\n", ret);
        return 1;
    }
#if 0 //用于在mcu端添加设备
    char *attrs = TciGetActivationAttrs();
    _dbg("Activation string: %s\n", attrs);
    free(attrs);
#endif
    //如果网络带端有问题，看实时图像时禁止云上传
    //opt = 1; TciSetSysOption(TCOPT_DISABLE_UPLOAD_WHEN_VIEWING, &opt);

#ifdef TG_MFGR_TOOL
#if 1
    struct SysCfg cfg = {
        .afmt = TCMEDIA_AUDIO_G711A,
        .nSamplesPerSec = 8000,
        .nBitsPerSample = 16,
        .nChannels = 1,

        //.nVideoChannels = 2,
        //.uHwFlags = HWFLAG_WIFI | HWFLAG_SDC
    };
    CtpSetSysCfg(&cfg);
#endif
    CtpRegisterHandler("cmd1", my_cmd1_handler);
    CtpRegisterHandler("colors", my_colors_handler);
    int InitCTP();
    InitCTP();
#endif

    const char *val = IpctGetFeature("BatteryCam");
    if(val && strcmp(val, "Dormant") == 0) {//低功耗设备先分配云存储缓冲区，立即可以准备上传的数据。见文档“"低功耗设备初始化"一节.
        TciAllocCloudBuffer(1<<20);
        if(early_cache)
            TciSetKeyVideoTime(0, 0, SA_time(NULL));
    }
    else
        early_cache = 0;

    //开启模拟程序给sdk喂数据。在调用TciAllocCloudBuffer()后就是安全的
    //如果有早期缓冲, 则要在TciSetKeyVideoTime()后才开始送数据
    val = IpctGetFeature("MultiChannels");
    int nchn = val?atoi(val):1;
    IpcSimulatorStart(nchn>=4?4:nchn);

    val = IpctGetFeature("Cap-Zoom");
    if(val) parseZoomCap(val);

    val = IpctGetFeature("AudioFmt");
    if(val) {
        char *colon = strchr(val, ':');
        if(colon) {
            int sr = atoi(colon+1);
            if(sr == 16000)
                _aFrameFlag = (AUDIO_SAMPLE_16K << 2)|(AUDIO_DATABITS_16 << 1)|AUDIO_CHANNEL_MONO;
        }
    }

    if(ud_evt_rec_len >= 0)
        TciSetEventRecordLength(ud_evt_rec_len);


    /* 在音视频模块启动后TciStart()前可以排队事件.但要到注册成功后才会上传。
     * 这个功能适用于低功耗设备*/
    if(early_event) {
        struct EventName {
            const char *val;
            ECEVENT evt;
        } maps[] = {
            { "call", ECEVENT_CALL },
            { "pir",  ECEVENT_PIR },
            { "body", ECEVENT_HUMAN_BODY },
            { "md",   ECEVENT_MOTION_DETECTED }
        };
        struct EventName *k = maps;
        int i;
        for(i=0; i<sizeof(maps)/sizeof(maps[0]); i++) {
            if(strcmp(maps[i].val, early_event) == 0) {
                sendEvent(maps[i].evt, NULL, NULL, SA_time(NULL), 0);
                break;
            }
        }
    }


    //sendEvent(ECEVENT_CALL, NULL, NULL, SA_time(NULL), 1);

#ifdef TG_MFGR_TOOL
    //本地烧号模式. 等待烧号
    if(test_mode == 2)
        while(!_uuid_) SA_Sleep(1000);
#endif

    void *saved_reg_info = NULL;
    int saved_reg_info_len = 0;
    if(_uuid_) {
#if defined(__LITEOS__)
#define REG_INFO_SAVED "/mnt/reg_info.saved"
        //TelnetCmd(1, "on");
        if(access("/mnt/registered.ini", F_OK) == 0)
#elif defined( __LINUX__ )
#define REG_INFO_SAVED "reg_info.saved"
        if(access("registered.ini",F_OK) == 0)
#elif defined(__ALI_OS__)
#define REG_INFO_SAVED "/mnt/sdcard/reg_info.saved"
        if(access("/mnt/sdcard/registered.ini", F_OK) == 0)
#elif defined(__JL_AC57__)
#define REG_INFO_SAVED CONFIG_ROOT_PATH"reg_info.saved"
        if(SA_FileExisted(CONFIG_ROOT_PATH"/registered.ini"))
#endif
            reg_mode = 2; //已注册
        if(reg_mode != 2) {
            FILE *fp = SA_fopen(REG_INFO_SAVED, "rb");
            if(fp) {
                saved_reg_info = malloc(1024);
                saved_reg_info_len = SA_fread(saved_reg_info, 1, 1024, fp);
                SA_fclose(fp);
                SA_remove(REG_INFO_SAVED);
            }
        }
    }

    if(reg_mode == 0 || reg_mode == 1) //未注册，启动Qrcode和AP模式配网
    {
        if(saved_reg_info) {
            TciSetRegisterConfiguration(saved_reg_info, saved_reg_info_len);
            free(saved_reg_info);
        }
        else {
            char cmd[128]; sprintf(cmd, "start-ap.sh %s", _uuid_);
            CallSystem(cmd);
            TciConfigWifi(GWM_QRCODE|GWM_AP); //在set_wifi()回调里配网

            if(reg_mode == 1) { //设备要重启才能转STA模式
                int len;
                void *data = TciGetRegisterConfiguration(&len);
                if(data) {
                    FILE *fp = SA_fopen(REG_INFO_SAVED, "wb");
                    SA_fwrite(data, 1, len, fp);
                    SA_fclose(fp);
                    exit(1);
                }
            }
            else {
                SA_Sleep(1000);
                char ss[10];
                _err("Waiting Lan to get ready..., press Enter to continue:"); SA_fflush(stdout);
                _Sim_input_con(ss, sizeof(ss));
            }
        }
    }
    if(reg_mode != 2) //not registered
        IpctResetSetting();

    //无ID
    if(test_mode == 1) {
        /*
         * 如果存在 *.key 文件，进入远程测试模式. 否则为本地测试模式
         * 测试模式需要设备先准备好网络
         */
        char keyfile[64];
        TciStartInTestMode(find_key(keyfile)?keyfile:NULL);
        while(1) SA_Sleep(1000*100);
    }

#if 0
    //TciSetP2pInfo("i8OmusTAtL3SkaKgx4e6pZmPu7fH0eTunobw+Zbg0sC7p52B9u7czbWmm4nw4N7PvqeWhvrt2cm1qZqN+eLawb6jkYD259jNtq2Yj/Xm2sayopmM/u3ey7yrlYj65NDKsa2RgPXq28q8oJ2A9+/Syb+rl+GYh+a1gIi24Y6HwsCjqZPug5WmtsbW/4vx9cLC3K+TlOztxaWN");
    //TciSetP2pInfo("i8OmusTAtL3SkaKgx4e6pZmPu7fH0eTunobw+Zbg08C0p5qB/e7Xzb6mkIn64NvAvqeChvftxsm2qZWN+eLVwbWjnYDz5NfNuK2ciP7h3MagopeT+eLey7erkI/65NzKv6qRh//q2Mq0o5iA9+/eyrTD/uHEl+bulMPo4eDk2MC1zOL7jJOgtt21n47i4LrLtqqEk/WH6w==");
    if(p2p_info) {
        ret = TciSetP2pInfo(p2p_info);
        if(ret) _err("TciSetP2pInfo failed\n");
        else _info("TciSetP2pInfo ok\n");
    }
#endif

    if(early_cache) {
        SA_Sleep(early_cache*1000);
        TciSetKeyVideoTime(0, 0, 0);
    }

    /* 
     * 正常工作模式 
     */
    ret = TciStart2(reg_mode==2, (1<<20), _uuid_);
    if(ret) return ret; //如果返回非0，意味着有不可恢复错
	//LogI("TciGetAiUuid:%s\n", TciGetAiUuid());
    //TciSetPowerOffStartDC(2, 3);

    //注册后的信息同步给mcu
    //{int len; unsigned char *sync = TciGetPlatConfig(&len); if(sync) { _dbg_bin("sync: ", sync, len); free(sync); } }

    if(start_gps) {
        run_repord_gps = 1;
        SA_HTHREAD thd;
        if(SA_ThreadCreate(thd, thread_RepordGpsInfo, NULL, "reportGpsInfo"))
            SA_ThreadCloseHandle(thd);
    }

#ifdef TG_SD_REC
    if(sd_path) TgRecInit(sd_path, 500<<10);
    PlayerSetDefaultMp4Reader();
#endif

    char line[1024];
    TG4GINFO t4i;
    int noSIM = 0;
    ECG4STATE g4_state = G4STATE_IDLE;
    memset(&t4i, 0, sizeof(t4i));
    /* information of 4g camera can be reported in get_feature callback, or call TciReport4GInfo() after TciStart() */
    const char *g4 = IpctGetFeature("4G");
    if(g4)
    {
        char *tok = NULL, *ptr = NULL;
        strcpy(line, g4);
        tok = strtok_r(line, ";", &ptr);
        while(tok)
        {
            if(strncmp(tok, "iccid:", 6) == 0)
                strcpy(t4i.iccid,tok + 6);
            else if(strncmp(tok, "imei:", 5) == 0)
                strcpy(t4i.imei, tok + 5);
            else if(strncmp(tok, "simtype:", 8) == 0)
                t4i.sim_type = strcmp("vsim", tok+8)==0?SIMT_VSIM:strcmp("esim", tok+8)==0?SIMT_ESIM:SIMT_PHY;
            tok = strtok_r(NULL, ";", &ptr);
        }
        TciReport4GInfoEx(&t4i, G4STATE_IDLE);
    }

    if(query_for_ota) {
        DEVICEOTAINFO ota;
        if(module_id_3rd) {
            //"aj_Lierda_kcn:10000104"
            char *colon = strchr(module_id_3rd, ':');
            if(colon) {
                *colon++ = '\0';
                if(TciQueryForOta2(module_id_3rd, colon, &ota) == 0) {
                    printf("<<---- Third-party firmware info --->>\n"
                            "size        :%d\n"
                            "verion      :%s\n"
                            "md5sum      :%s\n"
                            "url         :%s\n",
                            ota.size, ota. ver, ota.md5, ota.url);
                }
            }
        }
        else { //低功耗设备，不方便推送升级，采用设备主动查询的方式
            if(TciQueryForOTA(_uuid_, &ota) == 0) {
                printf("<<---- device upgrade info --->>\n"
                        "size        :%d\n"
                        "verion      :%s\n"
                        "md5sum      :%s\n"
                        "url         :%s\n",
                        ota.size, ota. ver, ota.md5, ota.url);
                TciPerformOTA(&ota);
            }
        }
    }

    loadHwAi();
    while(get_input(line, sizeof(line)))
    {
        uint8_t *buff = NULL;
        int pic_len = 0, et = 0;
        char *ptr, *scmd, *param = NULL;
        if( !(scmd = strtok_r(line, " \r\n", &ptr)) ) continue;

        if(scmd[0] == '?')
            printCommands();
        else if( ( strncmp(scmd, "snd", 3) == 0 && (et = ECEVENT_SOUND) )
                || ( strncmp(scmd, "pir", 3) == 0 && (et = ECEVENT_PIR) )
                || ( strncmp(scmd, "bd", 2) == 0 && (et = ECEVENT_HUMAN_BODY) )
                || ( strncmp(scmd, "spdup", 5)==0 && (et = ECEVENT_SPEED_UP) )
                || ( strncmp(scmd, "spdwn", 5) == 0 && (et = ECEVENT_SPEED_DOWN) )
                //|| ( strncmp(scmd, "call2", 5) == 0 && (et = ECEVENT_CALL2) )
                || ( strncmp(scmd, "call", 4) == 0 && (et = ECEVENT_CALL) )
                || ( strncmp(scmd, "stay", 4) == 0 && (et = ECEVENT_STAY) )
                || ( strncmp(scmd, "pass", 4) == 0 && (et = ECEVENT_PASSBY) )
                || ( strncmp(scmd, "templo", 6) == 0 && (et = ECEVENT_TEMPERATURE_L) )
                || ( strncmp(scmd, "temphi", 6) == 0 && (et = ECEVENT_TEMPERATURE_H) )
                || ( strncmp(scmd, "humhi", 5) == 0 && (et = ECEVENT_HUMIDITY_H) )
                || ( strncmp(scmd, "humlo", 5) == 0 && (et = ECEVENT_HUMIDITY_L) )
                || ( strncmp(scmd, "cry", 3) == 0 && (et = ECEVENT_CRY) )
                || ( strncmp(scmd, "enter", 5) == 0 && (et = ECEVENT_ENTER) )
                || ( strncmp(scmd, "leave", 5) == 0 && (et = ECEVENT_LEAVE) )
                || ( strncmp(scmd, "tumble", 5) == 0 && (et = ECEVENT_TUMBLE) )
                || ( strncmp(scmd, "park", 4) == 0 && (et = ECEVENT_PARK) )
                || ( strncmp(scmd, "smoke", 4) == 0 && (et = ECEVENT_SMOKE) )
                || ( strncmp(scmd, "setoff", 4) == 0 && (et = ECEVENT_SETOFF) )
                || ( strncmp(scmd, "snapshot", 4) == 0 && (et = ECEVENT_SNAPSHOT) )
                || ( strncmp(scmd, "x:", 2) == 0 && (et = ECEVENT_USER_DEFINED) )
                || ( strncmp(scmd, "xa:", 3) == 0 && (et = ECEVENT_USER_DEFINED) )
                || ( strncmp(scmd, "ai:", 3) == 0 && (et = ECEVENT_USER_DEFINED) )
                || ( isExtendedAiEvent(scmd) && (et = ECEVENT_USER_DEFINED) )
                ) {
            if(scmd[strlen(scmd)-1] != '0') {
                time_t now = time(NULL);
                char *evt_data = strtok_r(NULL, " \r\n", &ptr);
                sendEvent(et, et != ECEVENT_USER_DEFINED ? NULL : scmd, evt_data, now, 1);
                _t_pir = (et == ECEVENT_PIR) ? now : 0;
#ifdef TG_SD_REC
                if(sd_path) TgRecStart(0, et, 30);
#endif
            }
            else {
                if(et == ECEVENT_CALL/* || et == ECEVENT_CALL2*/)
                    TciStopEvent(et);
            }
        }
        else if(strcmp(scmd, "hangup") == 0) {
            TciHangup();
        }
        else if(strcmp(scmd, "feed") == 0 || strcmp(scmd, "feedm") == 0) {
            char *buff = NULL;
            int pic_len = 0;
            GetPic(GPT_MOTION, -1, &buff, &pic_len);
            TcuSendFeedingEvent(strcmp(scmd, "feedm")==0?1:0, 5, buff, pic_len);
        }
        else if(strcmp(scmd, "enable") == 0) {
            if( (param = strtok_r(NULL, " \r\n", &ptr)) ) {
                if(strcmp(param, "upload") == 0)
                    TciBackStoreEnableUpload(1);
                else if(strcmp(param, "bs") == 0)
                    TciBackStoreEnable(1);
            }
        }
        else if(strcmp(scmd, "disable") == 0) {
            if( (param = strtok_r(NULL, " \r\n", &ptr)) ) {
                if(strcmp(param, "upload") == 0)
                    TciBackStoreEnableUpload(0);
                else if(strcmp(param, "bs") == 0)
                    TciBackStoreEnable(0);
            }
        }
        else if(strncmp(scmd, "md", 2) == 0 || strncmp(scmd, "ai",2) == 0) {
            int evt = ECEVENT_MOTION_DETECTED;
            const char *val = IpctGetFeature("DeviceType");
            if(val && strcasecmp(val, "DriveRec") == 0)
                evt = ECEVENT_G_SENSOR;
            else {
                val = IpctGetFeature("BatteryCam");
                if(val && strcasecmp(val, "no") != 0)
                    evt = ECEVENT_PIR;
            }
            if(strncmp(scmd+3, "sitpose", 7) == 0)
                evt = ECEVENT_SITPOSE;
            if(scmd[2] != '0') {
                int is_ai_req = strncmp(scmd, "ai", 2) == 0;
                param = strtok_r(NULL, " \r\n", &ptr);
                if(is_ai_req && scmd[2] == '\0' && !param) {
                    extern char *data_dir;
                    sprintf(line, "ls -alF --color=auto %s/ai*.jpg", data_dir);
                    system(line);
                }
                else if( (is_ai_req && ( (!param && sprintf(line, "%s.jpg", scmd) && GetPicByName(line, &buff, &pic_len) == 0)
                                        || (param && sprintf(line, "ai-%s.jpg", param) && GetPicByName(line, &buff, &pic_len) == 0) )
                                ||
                         GetPic(is_ai_req?GPT_AI_BD:GPT_MOTION, 
                                (is_ai_req&&isdigit(scmd[2]))?(atoi(scmd+2)-1):-1, 
                                &buff, &pic_len) == 0) ) {
                    EVENTPARAM evtp;
                    memset(&evtp, 0, sizeof(evtp));
                    evtp.cbSize = sizeof(evtp);
                    evtp.event = evt;
                    evtp.tHappen = SA_time(NULL);
                    evtp.jpg_pic = pic_len?buff:NULL;
                    evtp.pic_len = pic_len;
                    evtp.evtp_flags = 1; //sdk call My_free(buff)
                    evtp.status = 1;
                    evtp.evt_data = (evt==ECEVENT_G_SENSOR&&scmd[2]=='1')?EVTDATA_SERIOUS_COLLISION:NULL;
                    TciSetEventEx(&evtp);
                }
            }
            else
            	TciStopEvent(evt);
        }
        else if(strcmp(scmd, "gosleep") == 0) {
            TciForceSleeping(0);
            _info("TciForceSleeping() done.\n");
            //TciSendLiveMessage(-1, -1, RTM_GOINGTO_SLEEP, 0, 0, NULL, 0);
        }
        else if(strncmp(scmd, "gps", 3) == 0) {
            if(scmd[3] != '0') {
                if(!run_repord_gps) {
                    run_repord_gps = 1;
                    SA_HTHREAD thd;
                    if(SA_ThreadCreate(thd, thread_RepordGpsInfo, NULL, "reportGpsInfo"))
                        SA_ThreadCloseHandle(thd);
                }
            }
            else
                run_repord_gps = 0;
        }
        else if(strcmp(scmd, "bat") == 0) {
            //"bat q,l,c
            int is_low=0;
            char *tok = strtok_r(NULL, ", ", &ptr);
            if(tok) {
                _qoe = atoi(tok);
                tok = strtok_r(NULL, ",: ", &ptr);
                if(tok) {
                    is_low = atoi(tok);
                    tok = strtok_r(NULL, ",: ", &ptr);
                    if(tok)
                        _charging = atoi(tok);
                }
            }
            TciReportBatteryStatus(_qoe, is_low, _charging);
        }
        else if(strcmp(scmd, "qoe") == 0) {
            char *tok = strtok_r(NULL, ", \r\n", &ptr);
            if(tok) {
                _qoe = atoi(tok);
                tok = strtok_r(NULL, ",: \r\n", &ptr);
                if(tok)
                    _charging = atoi(tok);
            }
            printf("New battery status: qoe:%d, charging:%d\n", _qoe, _charging);
        }
#if 0
        else if(strcmp(scmd, "setoff") == 0 || strcmp(scmd, "park") == 0) {
            _UserDefinedReport(strcmp(scmd, "setoff")==0?ECEVENT_SETOFF:ECEVENT_PARK);
        }
#endif
        else if(strcmp(scmd, "pm") == 0) {
            char *mode = strtok_r(NULL, ", \r\n", &ptr);
            if(mode) {
                _net_down_ = 0;
                if(strcmp(mode, "allon") == 0)
                    TciSetPowerMode(PM_ALLON);
                else if(strcmp(mode, "netdown") == 0) {
                    _net_down_ = 1;
                    TciSetPowerMode(PM_SLEEPABLE);
                }
                else if(strcmp(mode, "sleepable") == 0)
                    TciSetPowerMode(PM_SLEEPABLE);
            }
        }
        else if(strcmp(scmd, "err") == 0) {
            char *err = strtok_r(NULL, " \r\n", &ptr);
            char *detail = err?strtok_r(NULL, "\r\n", &ptr):NULL;
            if(err) TciReportError(err, detail);
        }
        else if(strcmp(scmd, "sdc err") == 0)
            _sdc_state = -1;
        else if(strcmp(scmd, "sdc ok") == 0)
            _sdc_state = 0;
        else if(strcmp(scmd, "sdc") == 0) {
            //sdc {total} {free}
            //sdc {state} --- state=0|-1
            extern int sdc_total, sdc_free;  //sd卡容量
            param = strtok_r(NULL, " \r\n", &ptr);
            if(param) {
                char *param2 = strtok_r(NULL, " \r\n", &ptr);
                if(param2) {
                    sdc_total = atoi(param);
                    sdc_free = atoi(param2);
                    _sdc_state = 0;
                }
                else
                    _sdc_state = atoi(param);
            }
            else
                _sdc_state = 0;
        }
        else if(strcmp(scmd, "rec") == 0)
            TciSetRtState(RT_STATE_RECORDING, (void *)1);
        else if(strcmp(scmd, "nrec") == 0)
            TciSetRtState(RT_STATE_RECORDING, NULL);
        else if(strncmp(scmd, "q", 1) == 0)
            break;
        else if(strcmp(scmd, "send") == 0)
            TciSendUserData(ptr, strlen(ptr));
        else if(g4 && strcmp(scmd, "net") == 0 && (param=strtok_r(NULL, " \r\n", &ptr)) ) {
            if(strcmp(param, "wifi") == 0 || strcmp(param, "lan") == 0) {
                noSIM = 0;
                g4_state = G4STATE_IDLE;
            }
            else if(strcmp(param, "sim") == 0) {
                noSIM = 0;
                g4_state = G4STATE_WORKING;
            }
            else if(strcmp(param, "nosim") == 0) {
                noSIM = 1;
                g4_state = G4STATE_IDLE;
            }

            TciReport4GInfoEx(&t4i, g4_state);
        }
        else if(strcmp(scmd, "wr") == 0) {
            char *s = strtok_r(NULL, " \r\n", &ptr);
            if(s) wk_reason = strdup(s);
            else wk_reason = NULL;
        }
#ifdef CONFIG_SOCKET_ON_UART
        else if(strcmp(scmd, "reset") == 0) {
            UnResetUart();
        }
#endif
        else if(strcmp(scmd, "getf") == 0) {
            param = strtok_r(NULL, ", \r\n", &ptr);
            int i;
            for(i=0; i<1; i++) {
                union TgfDest fdest;
                fdest.file.path = "abc.ota";
                char *fname = param?param:"fuhan_newfs_upgrade_v16.1.2.1-webrtc-ppcs.ota";
                ret = TciGetUserFile(fname, 1, &fdest);
                if(ret) _err("TciGetUserFile: %d\n", ret);

                EcFileLink flnk;
                if( (ret = TciQueryUserFileInfo(fname, &flnk)) == 0) {
                    _ok("TciQueryUserFileInfo: %s\n", fname);
                    printf("\turl: %s\n\tsize: %d\n\tmtd: ", flnk.url, flnk.fsize);
                    int k; for(k=0; k<16; k++) printf("%02x", flnk.md5[k]);
                    printf("\n");
                    ret = TciDownloadUserFile(&flnk, 1, &fdest, 20);
                    if(ret)
                        _err("TciDownloadUserFile: %d\n", ret);
                    else
                        _ok("TciDownloadUserFile() to %s\n", fdest.file.path);
                }
                else
                    _err("TciQueryUserFileInfo: %d\n", ret);
                sleep(1);
            }
        }
        else if(strcmp(scmd, "uploadlog") == 0)
            upload_log("icam365.log");
#ifdef CALLER_TEST
        //主叫
#if 0
        else if(strcmp(scmd, "login") == 0) {
            char *params[3] = { NULL };
            int nparam = 0;
            while( nparam < 3 && (params[nparam] = strtok_r(NULL, " \r\n", &ptr)) )
                nparam++;
            if(nparam >= 2) {
                int caller_test(const char *username, const char *password, const char *_client );
                caller_test(params[0], params[1], params[2]);
            }
        }
#endif
        else if(strcmp(scmd, "p2p") == 0) {
            char *param;
            param = strtok_r(NULL, " \r\n", &ptr);
            if(param) {
                int p2ptoken_test(const char *token, int channel, int vstream);
                p2ptoken_test(param, 0, 1);
            }
        }
#endif
    }


    LogI("Stop simulator...\n");
    IpcSimulatorStop();
    LogI("Stop tci service and cleanup...\n");
    TciStop();
    TciCleanup();
    IpcReleaseConfig();

    return 0;
}
