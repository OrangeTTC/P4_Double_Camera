#include "TgCloudApi.h"
#include "logfile.h"
#include "Playback.h"

//#define TANGE_SDC_STORAGE
#ifdef TANGE_SDC_STORAGE
//#include "storage.h"
#include "tgrec.h"
int Storage_Format()
{
    //TODO sd卡格式化
    return -1;
}
#endif

int PlaybackCmd(p2phandle_t handle, int type, const void *buf, int size)
{
    int ret;
    switch(type)
    {
    case TCI_CMD_RECORD_PLAYCONTROL:
        {
            Tcis_PlayRecord *p = (Tcis_PlayRecord *)buf;
            Tcis_PlayRecordResp res;

            res.command = p->command;

            res.result = 0;
            if(p->command == TCIC_RECORD_PLAY_START) { //开始回放
                LogV("TCIC_RECORD_PLAY_START: %u-%d-%d %d:%d:%d\n",
                        p->stTimeDay.year,p->stTimeDay.month,p->stTimeDay.day,p->stTimeDay.hour,p->stTimeDay.minute,p->stTimeDay.second);
                if(Playback_StartPlayback(handle, &p->stTimeDay, p->Param & 0x02) != 0)
                    res.result = -1;
            }
            else if(p->command == TCIC_RECORD_PLAY_PAUSE) { //暂停回放
                LogV("TCIC_RECORD_PLAY_PAUSE\n");
                Playback_PausePlayback(handle);
            }
            else if(p->command == TCIC_RECORD_PLAY_CONTINUE) { //继续回放
                LogV("TCIC_RECORD_PLAY_CONTINUE\n");
                Playback_ContinuePlayback(handle);
            }
            else if(p->command == TCIC_RECORD_PLAY_STOP) { //结束回放
                Playback_StopPlayback(handle);
                LogV("TCIC_RECORD_PLAY_STOP\n");
            }
            else if(p->command == TCIC_RECORD_PLAY_FORWARD) { //倍速
                LogV("TCIC_RECORD_PLAY_FOrWARD: %d\n", p->Param);
                Playback_SetXRatePlay(handle, p->Param);
            }

            TciSendCmdResp(handle, TCI_CMD_RECORD_PLAYCONTROL_RESP, (char *)&res, sizeof(Tcis_PlayRecordResp));
        }
        break;

    case TCI_CMD_LISTEVENT_REQ:
        {
            Tcis_ExListEventReq *p = (Tcis_ExListEventReq *)buf;

            time_t tStart = TcuTimeDay2T(&p->stStartTime);
            time_t tEnd = TcuTimeDay2T(&p->stEndTime);
            LogV("TCI_CMD_LISTEVENT_REQ: start %d-%d-%d %d:%d:%d event[%d], end %d-%d-%d %d:%d:%d]\n",
                    p->stStartTime.year, p->stStartTime.month, p->stStartTime.day, p->stStartTime.hour, p->stStartTime.minute, p->stStartTime.second, p->event,
                    p->stEndTime.year, p->stEndTime.month, p->stEndTime.day, p->stEndTime.hour, p->stEndTime.minute, p->stEndTime.second);

            // 获取SD卡事件列表
            Playback_GetTimeLineSection(handle, (uint64_t)tStart, (uint64_t)tEnd);
        }
        break;


#ifdef TANGE_SDC_STORAGE
    case TCI_CMD_GET_EXTERNAL_STORAGE_REQ: 
        {
            Tcis_SDCapResp resp;
            memset(&resp, 0, sizeof(resp));
            resp.channel = 0;

            int total, _free;
            if(TgRecGetSpace(&total, &_free) < 0) {
                resp.total = -1;    //MB
                resp.free = -1;     //MB
            }
            else {
                resp.total = total;
                resp.free = _free;
            }

            printf("TCI_CMD_GET_EXTERNAL_STORAGE_REQ %d %d \n", resp.total, resp.free);
            TciSendCmdResp(handle, TCI_CMD_GET_EXTERNAL_STORAGE_RESP, (char *)&resp, sizeof(Tcis_SDCapResp));
        }
        break;

    case TCI_CMD_FORMATEXTSTORAGE_REQ:
        {
            printf("TCI_CMD_FORMATEXTSTORAGE_REQ ...\n");
            TciBackStoreEnable(0); //在开启sd卡作为云存后备时调用
            TgRecUninit();

            //TODO: SD卡格式化...
            ret = Storage_Format();

            Tcis_FormatExtStorageResp formatRes;
            if ( ret == 0 ) {
                formatRes.storage = 0;
                formatRes.result = 0;

                extern char *sd_path;
                TgRecInit(sd_path, 512<<10);

                TciBackStoreEnable(1); //在开启sd卡作为云存后备时调用
            }
            else {
                formatRes.storage = 0;
                formatRes.result = 1;
            }

            printf("TCI_CMD_FORMATEXTSTORAGE_REQ ret %d\n", ret);
            TciSendCmdResp(handle, TCI_CMD_FORMATEXTSTORAGE_RESP, (char *)&formatRes, sizeof(Tcis_FormatExtStorageResp));
        }
        break;
#endif

    default:
        return -1;
    }
    return 0;
}
