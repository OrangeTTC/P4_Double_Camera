/** \file lan_demo.c 
 *  \brief 本地(例如楼宇对讲)p2p 服务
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


#ifdef __JL_AC57__
#include "app_config.h"
#include "jl_paramf.c"
#endif
#if defined(__LINUX__) || defined(__LITEOS__)
#include <signal.h>
#endif

struct TciCB _tci_cb;
uint16_t _aFrameFlag = (AUDIO_SAMPLE_8K << 2)|(AUDIO_DATABITS_16 << 1)|AUDIO_CHANNEL_MONO;

#define CallSystem(s) printf("call: %s\n", s);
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
int on_status(int status, const void *pData,  int len)
{
	switch(status)
	{
		case STATUS_LOGON:
			LogI("STATUS_LOGON\n");
			break;
		case STATUS_LOGOFF:
			LogI("STATUS_LOGOFF\n");
			break;
        case STATUS_AP_CONNECT:
        	LogI("STATUS_AP_CONNECT\n");
        	break;
        case STATUS_STREAMING:
            LogI("Num of clients in streaming: %d\n", (int)(long)pData);
            if((long)pData)
                ;//stop hiberation downcounter
            else
                ;//start hiberation downcounter
            break;
        case STATUS_IDLE:
            break;

        case STATUS_SWD_TIMEOUT:
            printf("soft watchdog for %s timeouted.\n", (const char*)pData);
            break;

		default:
			LogI("unkown status [%d]\n", status);
	}
    return 0;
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
#if 0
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

int request_iframe_ex(int channel, int vstream)
{
    LogI("Request I-Frame of stream %d:%d", channel, vstream);
    IpcSimulatorReqIFrame(channel, vstream);
    return 0;
}

void transfer_stat(const struct TransStatUser *_stat)
{
    _info("%d:%d:%d:%s ==> Buffed:%d, Sent:%d, Thrown:%d, Total:%d, Interval:%d\n", 
            (int)_stat->id, (int)_stat->vchannel, (int)_stat->vstream, _stat->is_igop?"full":"psec",
            _stat->nBytesInBuff, _stat->nBytesSent, _stat->nBytesThrow, _stat->nBytesTotal, _stat->msStatInterval);
}

//-------------- p2p命令处理：_Handle_P2p_Cmd ---------------------
void switch_quality(int channel, int stream, const char *qstr)
{
    LogI("Switch quality of stream:%d to qstr:%s\n", stream, qstr);
}

int Handle_P2p_Cmd(p2phandle_t handle, int cmd, const void *buf, int size)
{
	switch(cmd)
	{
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

		case TCI_CMD_DEV_REBOOT_REQ:
		{
			printf("TCI_CMD_DEV_REBOOT_REQ\n");
			Tcis_DevRebootResp resp;
			resp.result = 0;
			TciSendCmdResp(handle, TCI_CMD_DEV_REBOOT_RESP, (char *)&resp, sizeof(Tcis_DevRebootResp));
			// TODO
			// 重启设备
            exit(1);
		}
		break;

        case 0x9000: //自定义的命令: 0x9000 ~ 0xfffe
            { //模拟传回一个文件
                const int PIC_LEN = 16*1024;
                char *resp = (char*)malloc(PIC_LEN);
                memset(resp, 'A', PIC_LEN);
                resp[PIC_LEN-1] = 0;
                TciSendCmdResp(handle, cmd, resp, PIC_LEN);
                free(resp);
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


//g++版本低于4.7，不支持 .member = xxx 这样的初始化方式 -- song
static void init_tcicb()
{
    _tci_cb.get_info = get_info;
    _tci_cb.get_feature = get_device_feature;
    _tci_cb.get_state = get_device_state,
    _tci_cb.on_apmode_login = on_apmode_login;
#if 0
    _tci_cb.qrcode_start = on_qrcode_start;
    _tci_cb.qrcode_get_y_data = on_get_y_data;
    _tci_cb.qrcode_end = on_qrcode_end;

    _tci_cb.on_ota_download_start = on_ota_download_start;
    _tci_cb.on_ota_download_data = on_ota_download_data;
    _tci_cb.on_ota_download_finished = on_ota_download_finished;
#endif
    _tci_cb.on_talkback_start = on_talkback_start;
    _tci_cb.talkback = talkback;
    _tci_cb.on_talkback_stop = on_talkback_stop;

    _tci_cb.snapshot = snapshot;
    _tci_cb.set_wifi = set_wifi;
    //_tci_cb.set_timezone = set_timezone;
    //_tci_cb.set_time = set_time;
    _tci_cb.on_status = on_status;

    //_tci_cb.request_iframe = request_iframe;
    //_tci_cb.log = on_log;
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
        err = TciSendFrameEx(channel, stream, tm, pFrame, length, ts, isKeyFrame);
    if(err) {
        _err("TciSendFrame failed. channel:%d, media:%d\n", stream, tm);
    }
}

/*不支持回放*/
void ipc_send_pb_frame(p2phandle_t handle, int id_mt, const uint8_t *frame, int length, uint32_t ts, int isKeyFrame)
{
}

void _printUsage()
{
    printf("Usage: demo {-u UUID | -T TESTMODE} [-r REGMODE] [-t] [-v N] [-c] [-m MAXCONN]"
            " [-C [-p port]]");
    IpcSimulatorPrintOptionsUsage(0);
    printf("\n");
    printf("REGMODE:\n");
    printf("\t0:  wifi\n");
    printf("-v N  log level\n");
    printf("-c    output transfer statistics\n");
    printf("TESTMODE:\n");
    printf("\t1   Mode 1. Get p2p id from server, then test via p2p.\n\t\tIf has key file, p2p id is  from remote server, otherwise, local server\n");
    printf("\t2   Mode 2. By local CTP\n");
    printf("-m MAXCONN     Set the maximum connections\n");
    printf("\t1   mode 1: If has key file, remote test mode, otherwise, local testmode\n");
    printf("-C    Receive command from network\n");
    printf("-p port  The port to receive command. default is 4321\n");
    IpcSimulatorPrintOptionsUsage(1);
}
#define printUsage() do { _printUsage(); return 1; } while(0)

//-----------------------------------------------------------
#ifdef __PLATFORM_liteos__
#include "liteos_hi1131.c"
#elif defined(PLATFORM_liteos_gk7202)
#include "liteos_gk7202.c"
#endif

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
    socklen_t sa_len = sizeof(sa);
    int rlen = recvfrom(sock_stdin, line, size, 0, (struct sockaddr*)&sa, &sa_len);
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
    printf("q              -       quit\n");
    printf("--------------------- END OF COMMANDS LIST  ------------------\n");
}

#if defined(__LINUX__) || defined(__ALI_OS__)
int main(int argc, char *argv[])
#else
int demo_test(int argc, char **argv)
#endif
{
    int ret;
    int opt, reg_mode=-1, test_mode=0;
    char short_opts[64] = "u:r:tv:cT:m:q:Cp:Z:"
        ;
    char *(*get_input)(char *, int size);
    const char *option;
    struct option longopts[] = {
        { NULL, 0, 0, 0 }
    };
    int opt_idx = 0;
    int log_lvl = -1, test_env = 0;

    printf("**** tg_demo: build at %s %s ****\n\n", __DATE__, __TIME__);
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
#endif


    get_input = _Sim_input_con;
#if defined(__LITEOS__) || defined(__JL_AC57__) || defined(__LINUX__) || defined(__ALI_OS__)
    if( (option = IpctGetSetting("input_from_net")) && atoi(option) > 0 )
        get_input = _Sim_input_net;
#endif
#ifdef __LINUX__
        signal(SIGCHLD, SIG_IGN);
#endif

    IpcLoadConfig(_cwd);

    if( (option = IpctGetSetting("loglevel")) )
        log_lvl = atoi(option);
    _uuid_ = IpctGetSetting("uuid");

    //opt = 1.5*1024*1024; TciSetSysOption(TCOPT_MAX_DATAFILE_SIZE, &opt);

#ifndef __ALI_OS__ //alios not support getopt()
    IpcSimulatorGetShortOptions(short_opts + strlen(short_opts), 32);
    while((opt = getopt_long(argc, argv, short_opts, longopts, &opt_idx)) >= 0)
    {
        switch(opt)
        {
        case 'u':
            _uuid_ = optarg;
            break;
        case 'r':
            reg_mode = atoi(optarg);
            break;
        case 0: //long options
            break;
        case 'T':
            test_mode = atoi(optarg);
            break;
        case 'v':
            LogfSetLevel(atoi(optarg));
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
        case 'q':
            qr_file = optarg;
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

    /* 
     * 这里才真正开始sdk的初始化 
     */
    init_tcicb();
    TciSetCallback(&_tci_cb);
    TciSetCmdHandler(Handle_P2p_Cmd);

//===================================================================

    //TciInit(_cwd, _uuid_);
    ret = TciInit(_cwd, _uuid_);
    if(ret)
    {
        LogE("TciInit retur %d\n", ret);
        return 1;
    }

#ifdef TG_MFGR_TOOL
    int InitCTP();
    InitCTP();
#endif
    const char *val;

    IpcSimulatorStart(1);

    val = IpctGetFeature("AudioFmt");
    if(val) {
        char *colon = strchr(val, ':');
        if(colon) {
            int sr = atoi(colon+1);
            if(sr == 16000)
                _aFrameFlag = (AUDIO_SAMPLE_16K << 2)|(AUDIO_DATABITS_16 << 1)|AUDIO_CHANNEL_MONO;
        }
    }

#ifdef TG_MFGR_TOOL
    //本地烧号模式. 等待烧号
    if(test_mode == 2)
        while(!_uuid_) SA_Sleep(1000);
#endif

    if(_uuid_) {
#if defined(__LITEOS__)
        //TelnetCmd(1, "on");
        if(access("/mnt/registered.ini", F_OK) == 0)
#elif defined( __LINUX__ )
        if(access("registered.ini",F_OK) == 0)
#elif defined(__ALI_OS__)
        if(access("/mnt/sdcard/registered.ini", F_OK) == 0)
#elif defined(__JL_AC57__)
        if(SA_FileExisted(CONFIG_ROOT_PATH"/registered.ini"))
#endif
            reg_mode = 2; //已注册
    }

    if(reg_mode == 0 || reg_mode == 1) //未注册，启动Qrcode和AP模式配网
    {
        char cmd[128]; sprintf(cmd, "start-ap.sh %s", _uuid_);
        CallSystem(cmd);
        TciConfigWifi(GWM_QRCODE|GWM_AP); //在set_wifi()回调里配网

        SA_Sleep(1000);
        char ss[10];
        _err("Waiting Lan to get ready..., press Enter to continue:"); SA_fflush(stdout);
        _Sim_input_con(ss, sizeof(ss));
    }
    if(reg_mode != 2) //not registered
        IpctResetSetting();


    ICECONFIG cfgs[] = {
        { "127.0.0.1", 3478, "username", "password", 0 }
    };
    TciLocalStart("wss://127.0.0.1:12345", cfgs, sizeof(cfgs)/sizeof(ICECONFIG));


    char line[128];
    while(get_input(line, sizeof(line)))
    {
        char *ptr, *scmd;
        if( !(scmd = strtok_r(line, " \r\n", &ptr)) ) continue;

        if(scmd[0] == '?')
            printCommands();
        else if(strncmp(scmd, "q", 1) == 0)
            break;
#if 0//def CALLER_TEST
        //主叫
        else if(strcmp(scmd, "p2p") == 0) {
            char *params[3] = { NULL };
            int nparam = 0;
            while( nparam < 3 && (params[nparam] = strtok_r(NULL, " \r\n", &ptr)) )
                nparam++;
            if(nparam >= 2) {
                int p2ptoken_test(const char *token, int channel, int vstream);
                p2ptoken_test(params[0], 0, 1);
            }
        }
#endif
    }


    LogI("Stop simulator...\n");
    IpcSimulatorStop();
    LogI("Stop tci service and cleanup...\n");
    TciCleanup();
    IpcReleaseConfig();

    return 0;
}
