#include "TgCloudApi.h"  // <-- 唯一必须包含的头文件

#include "platforms.h"
#include "ipc_tool.h"
#include "logfile.h"

struct IpcWorkParam g_IpcParam;
struct IpcLic g_Lic;

//TODO: 重启cpu
void cpu_reset() {}

void ResetAndReboot()
{
    printf("Reset setting and reboot camera ....\n");
    //复位配置
    IpctResetSetting(&g_IpcParam);

	cpu_reset();
}
//------------ 以下是要注册到SDK的SDK内部事件回调函数 ------------------------

/* 设备能力级. 完整描述参见文档 */
int get_device_feature(const char* key, char* buf, int bytes)
{
    printf("%s, get %s\n", __FUNCTION__, key);
    if (strcmp(key, "Microphone") == 0) {
        strncpy(buf, "Yes", bytes);
    }
    else if(strcasecmp(key, "BatteryCam") == 0) {
        return -1;//strcpy(buf, "Solar"); //Should be: Dormant
    }
    else if(strcasecmp(key, "DeviceType") == 0) {
        //strcpy(buf,  "LockBell");
        strcpy(buf, "IPC"); //设为IPC是为了方便调试，实际应为 LockBell
    }
    else {
        return -1;
    }

	return 0;
}

/** @name 设备参数默认值
  */
int get_device_state(const char* key, char* buf, int bytes)
{
#if 0 //Get MAC
    if(strcasecmp(key, "mac") == 0) {
        strcpy(buf, "112233445566");
    }
    else
#endif
        return -1;

	return 0;
}

int get_info(TCIDEVICEINFO *info)
{
    /* TODO: 根据产品设计填充本结构 */
    strcpy(info->firmware_id, "tg_db_txw81x_001"); //由平台分配
    strcpy(info->vendor, "Tange");
    info->device_type[0] = '\0'; //未用到. 设备类型要在 get_featur("DeviceType", ...) 回调里返回
    strcpy(info->firmware_ver, "01000001"); //固件版本
    strcpy(info->model, "TXW818-DB-001"); //产品型号
    return 0;
}

int on_apmode_login(const char *user, const char *key)
{
    return 0;
}

//-----------------------------------------------------------
int on_ota_download_start(const char *new_version, unsigned int size)
{
	/*应用在此停止录像、清除缓存等相关资源释放*/
	
	/* 分配内存或创建文件，准备在之后写入升级包数据 */

	return 0; //准备好升级后返回0
}

int on_ota_download_data(const uint8_t *buff, int size)
{
	LogI("size:%d\n", size);
	//写入升级包数据
	
    return 0;
}

int on_ota_download_finished(int status)
{
	LogI("status:%d\n", status);
	if(status == 0) //ok
	{
		_ok("success!!\n");
		//.关闭看门狗，执行升级
	}
	else //if(status == 1)
	{
		//下载失败，基本应该重启
	}
    return 0;
}
//-----------------------------------------------------------
int on_status(int status, const void *pData,  int len)
{
	//LogI("on status : %d\r\n", status);

	switch(status)
	{
		case STATUS_LOGON:
			LogI("STATUS_LOGON\n");
			if(!(g_IpcParam.flags & IPCP_F_BIND_TO_USER)) {
                g_IpcParam.flags |= IPCP_F_BIND_TO_USER;
                IpctSaveSetting(&g_IpcParam);
			}
			break;
		case STATUS_LOGOFF:
			LogI("STATUS_LOGOFF\n");
			break;
		case STATUS_DELETED:
			LogI("STATUS_DELETED\n");
			IpctResetSetting(&g_IpcParam);
			//sync...
            //reboot
			cpu_reset();
			break;
        case STATUS_UPDATE_SERVICE:
            {
                TCISERVICEINFO *svc = (TCISERVICEINFO*)pData;
                LogI("STATUS_UPDATE_SERVICE type: %d, will expiration at utc time %ld\n", svc->serviceType, (long)svc->expiration);
            }
            break;

        case STATUS_IDLE:
            if(len) {
                //TODO: 低功耗设备在这里做休眠准备。返回0表示同意进入休眠，返回>0为下次重试的间隔
				return -1;  //不休眠
			}
			else {
				//TODO: Power off
			}
            break;

        case STATUS_SWD_TIMEOUT:
            printf("Soft watchdog %s timeouted.\n", (const char*)pData);
			cpu_reset();
            break;

		default:
			;//LogI("unkown status [%d]\n", status);
	}
    return 0;
}

int on_qrcode_start() { return -1; }
int on_get_y_data(uint8_t **ppYBuff, int *width, int *height) { return -1; }
void on_qrcode_end(uint8_t *pYBuff) { }

//int snapshot(int type, uint8_t **ppJpg, int *size) { return -1; }

// TODO: setup wifi STA
int wifi_setup_sta(const char *ssid, const char *key) { return -1; }

// TODO: setup wifi to AP mode, with ssid being "AICAM_{uuid}"
void wifi_setup_ap(const char *uuid) {}


int set_wifi(int is_switching, const char *ssid, const char *key)
{
    LogI("is_switching:%d. ssid:%s, key:%s", is_switching, ssid, key);
    wifi_setup_sta(ssid, key);
    //TODO: 检查配网是否成功。不成功给出提示并返回 -1

    strncpy(g_IpcParam.wifi_ssid, ssid, sizeof(g_IpcParam.wifi_ssid));
    strncpy(g_IpcParam.wifi_key, key, sizeof(g_IpcParam.wifi_key));
    if(is_switching/*g_IpcParam.flags & IPCP_F_BIND_TO_USER*/) //-- 这个是添加后修改wifi配置，要立即保存。添加设备时可以放到on_status(STATUS_LOGON) 再保存
        IpctSaveSetting(&g_IpcParam);
		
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
    printf("tz=%s, offset=%d\n", tzs, o);
    return o;
}

// TODO: 保存时间到RTC;
static int _setRtc(time_t time)
{
    struct tm *tm = gmtime(&time);
#if 0
    st.year = _tm.tm_year + 1900;
    st.month = _tm.tm_mon + 1;
    st.day = _tm.tm_mday;
    st.hour = _tm.tm_hour;
    st.min = _tm.tm_min;
    st.sec = _tm.tm_sec;
#endif
    return 0;
}
int set_timezone(const char *tzs)
{
	LogI("timezone: %s\n", tzs);
    //tzs like: GMT+8
    // 符号同POSIX规范是反的, 需要交换: '+' <-> '-'
    char tz[16];
    strcpy(tz, tzs);
    if(tz[3] == '+') tz[3] = '-';
    else if(tz[3] == '-') tz[3] = '+';
    setenv("TZ", tz, 1);

    _setRtc(time(NULL));

    return 0;
}
int set_time(time_t time)
{
    struct timeval tv = {time, 0};
    settimeofday(&tv, NULL);
    _setRtc(time);
    return 0;
}


int on_talkback_start();
int talkback(TCMEDIA at, const uint8_t *audio, int len);
void on_talkback_stop();


//int request_iframe_ex(int channel, int vstream) { LogI("Request I-Frame of stream %d:%d", channel, vstream); return 0; }
//int on_log(int action, char *path) { return 0; }
//void switch_quality(int channel, int stream, const char *qstr) { }

//-------------- p2p命令处理：_Handle_P2p_Cmd ---------------------

//p2p命令处理入口。注册到SDK
int Handle_P2p_Cmd(p2phandle_t handle, int cmd, const void *buf, int size)
{
	switch(cmd)
	{
		case TCI_CMD_DEV_REBOOT_REQ:
		{
			printf("TCI_CMD_DEV_REBOOT_REQ\n");
			Tcis_DevRebootReq *req = (Tcis_DevRebootReq *)buf;
			Tcis_DevRebootResp resp;
			resp.result = 0;
			TciSendCmdResp(handle, TCI_CMD_DEV_REBOOT_RESP, (char *)&resp, sizeof(Tcis_DevRebootResp));
			// TODO
			SA_Sleep(2); //其它清理操作 ....

			// 重启设备
			cpu_reset();
		}
		break;

		//p2p 异常断开时候，应用可做相关处理
		case TCI_CMD_SESSION_CLOSE:
		{
			//如停止正在进行的SD回放
			LogI("TCI_CMD_SESSION_CLOSE\n");
		}
		break;

        case TCI_CMD_GET_BATTERY_STATUS:
            {
                printf("TCI_CMD_GET_BATTERY_STATUS\n");
                Tcis_GetBatteryStatusResp resp;
                resp.batteryMode = 0;  //0-放电，1-充电
                resp.batteryPower = 50; //0-100(%),-1(未知)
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

        default:
            TciSendCmdRespStatus(handle, cmd, TCI_E_UNSUPPORTED_CMD);
			printf("non-handle cmd[%X]\n", cmd);
	}

	return 0;
}

static struct TciCB _tci_cb;

//g++版本低于4.7，不支持 .member = xxx 这样的初始化方式 -- song
static void init_tcicb()
{
    _tci_cb.get_info = get_info;
    _tci_cb.get_feature = get_device_feature;
    _tci_cb.get_state = get_device_state,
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

    //_tci_cb.snapshot = snapshot;
    _tci_cb.set_wifi = set_wifi;
    _tci_cb.set_timezone = set_timezone;
    _tci_cb.set_time = set_time;
    _tci_cb.on_status = on_status;

    //_tci_cb.request_iframe = request_iframe;
    //_tci_cb.log = on_log;
    //_tci_cb.request_iframe_ex = request_iframe_ex;
    //_tci_cb.switch_quality = switch_quality;

    //_tci_cb.trans_stat = transfer_stat;
};

int _icam_ready_ = 1;
static char _net_ready = 0; //0:not ready; 1:ap started; 2: lan ok
void NetworkReady(int state/*0:not ready; 1:ap started; 2: lan ok*/) { _net_ready = state; }

int IpcEntry()
{
    int ret;

    printf("**** tg_demo: build at %s %s ****\n\n", __DATE__, __TIME__);
    LogfSetLevel(6); //-- for debug
    //TciSelectEnvironment(1);  //设置测试环境

    extern struct paramf_ops _sample_paramf_ops;
    TciSetParamFileOps(&_sample_paramf_ops);   //TODO: 配置文件读写接口. 实现在ipc_tool.c
	
    IpctLoadSetting(&g_IpcParam);
    IpctLoadLicsence(&g_Lic);

    init_tcicb();
    TciSetCallback(&_tci_cb);
    TciSetCmdHandler(Handle_P2p_Cmd);
//------------------------------------------------
    //strcpy(g_Lic.uuid, "483RA777UECY");
    printf("uuid = %s\n", g_Lic.uuid);
    if(!g_Lic.uuid[0]) { 
		strcpy(g_Lic.uuid,
               //"483RA777UECY"
               //"388TMGM8WQQ2"
               //"388VD79DAKXN"
               //"388R97D9GMRE"
			   //"6BA5NKGKKVLE,qoppTDqDUiGFS6Ot0sw0JFgKd9hpoa11" //songzc
               "7337E8Z33Y7KS"
               );
    }
    //int opt = 1; TciSetSysOption(TCOPT_PROBE_HEARTBEAT_INTERVAL, &opt);
//------------------------------------------------

    ret = TciInit(NULL, g_Lic.uuid);
    if(ret) {
        LogE("TciInit retur %d\n", ret);
        return 1;
    }
    TciSetMaxP2pClientsNum(1);

    int reg_mode = 2;
    if(g_IpcParam.flags & IPCP_F_BIND_TO_USER)
        reg_mode = 2; //已注册
LogV("g_IpcParam.flags=0x%X, reg_mode=%d\n", g_IpcParam.flags, reg_mode);
    //reg_mode = 0;

    if(reg_mode != 2) //not registered
        IpctResetSetting(&g_IpcParam);
    else {
        //TODO: setup STA
        //wifi_setup_sta(g_IpcParam.wifi_ssid, g_IpcParam.wifi_key);
    }

    if(reg_mode == 0) //未注册
    {
        //TODO: 检查当前网络连接方式

        //如果设备是WiFi网络, 进入配网模式(例如AP配网)
        //TODO: setup AP
        //wifi_setup_ap(g_Lic.uuid);
		printf("Config wifi ...\n");
        TciConfigWifi(/*GWM_QRCODE|*/GWM_AP); //阻塞直到配网完成。在set_wifi()里接收wifi配置并配网
		printf("Config wifi finished.........\n");
    }

    //TODO: 等待网络准备好
    //while(!net_ready()) SA_Sleep(1000);
	

	printf("TciStart......\n");
    ret = TciStart(reg_mode==2, 0);

    _icam_ready_ = 1;

	printf("Ipc Started.\n");
    return ret;
}

//TODO: 在获取到音视频流后调用  TciSendFrameEx()
//      下面是发送视频的例子
#if 0
void video_live_thread(void)
{
    while(1)
    {
        frame = get_video_frame();

        /* jpeg 流 */
        if(frame)
        {
            // 去掉图片可能存在的填充字节
            for(; frame->len > 80; frame->len--) {
				if(frame->data[frame->len - 2] == 0xff && frame->data[frame->len - 1] == 0xd9) {
					break;
				}
			}
			TciSendFrameEx(0, 0, TCMEDIA_VIDEO_JPEG, frame->data, frame->len, frame->timestame/*以ms为单位的时间戳*/, 1);
        }

        /* h264 流 */
        if(frame)
    	    TciSendFrameEx(0, 0, TCMEDIA_VIDEO_H264, frame->data, frame->len, frame->timestame/*以ms为单位的时间戳*/, 0);
    }
}

void audio_live_thread(void)
{
    uint32_t ts = get_current_ts();
    while(1)
    {
        frame = get_g711a_frame();  //8000/16b/mono

		TciSendFrameEx(0, 0, TCMEDIA_AUDIO_G711A, frame->data, frame->len, ts/*以ms为单位的时间戳*/, 0);
        ts += 40; //音频包取固定大小，时间戳偏移就是加一个固定值。例如frame->len==320， 这个固定值就是40(ms)
    }
}
#endif
