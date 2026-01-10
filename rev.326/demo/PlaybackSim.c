#include "TgCloudApi.h"
#include "logfile.h"
#include "ipc_simulator.h"

extern int _sdc_state, sdc_total, sdc_free;

int IpcSimulatorSDCmd(p2phandle_t handle, int cmd, const void *buf, int size)
{
    switch(cmd)
    {
    case TCI_CMD_LISTEVENT_REQ:
        {
            printf("TCI_CMD_LISTEVENT_REQ\n\n");
            Tcis_ExListEventReq *p = (Tcis_ExListEventReq *)buf;

            printf("start year = [%d] montth = [%d] day = [%d] hour = [%d] min = [%d] sec = [%d] event = [%d]\n",
                    p->stStartTime.year,p->stStartTime.month,p->stStartTime.day,p->stStartTime.hour,p->stStartTime.minute,p->stStartTime.second,p->event);
            printf("end year = [%d] montth = [%d] day = [%d] hour = [%d] min = [%d] sec = [%d]\n",
                    p->stEndTime.year,p->stEndTime.month,p->stEndTime.day,p->stEndTime.hour,p->stEndTime.minute,p->stEndTime.second);
            // TODO
            // 获取SD卡事件列表
            IpcSimulatorGetEventList(handle, p);
        }
        break;
    case TCI_CMD_RECORD_PLAYCONTROL:
        {
            Tcis_PlayRecord *p = (Tcis_PlayRecord *)buf;
            Tcis_PlayRecordResp res;

            res.command = p->command;
            res.result = 0;
            if(p->command == TCIC_RECORD_PLAY_START) { //开始回放
                printf("TCIC_RECORD_PLAY_START: year=%u mon=%d data=%d hour=%d min=%d sec=%d\n",
                        p->stTimeDay.year,p->stTimeDay.month,p->stTimeDay.day,p->stTimeDay.hour,p->stTimeDay.minute,p->stTimeDay.second);
                if(IpcSimulatorPbStart(handle, &p->stTimeDay, p->Param & 2) != 0)
                    res.result = -1;
            }
            else if(p->command == TCIC_RECORD_PLAY_PAUSE) { //暂停回放
                printf("TCIC_RECORD_PLAY_PAUSE\n");
                IpcSimulatorPbPause(handle);
            }
            else if(p->command == TCIC_RECORD_PLAY_CONTINUE) { //继续回放
                printf("TCIC_RECORD_PLAY_CONTINUE\n");
                IpcSimulatorPbContinue(handle);
            }
            else if(p->command == TCIC_RECORD_PLAY_STOP) { //结束回放
                printf("TCIC_RECORD_PLAY_STOP\n");
                IpcSimulatorPbStop(handle);
            }
            else if(p->command == TCIC_RECORD_PLAY_FORWARD)
            {
                printf("TCIC_RECORD_PLAY_FORWARD\n");
                IpcSimulatorPbSetRate(handle, p->Param);
            }
            else
                res.result = -3;

            TciSendCmdResp(handle, TCI_CMD_RECORD_PLAYCONTROL_RESP, (char *)&res, sizeof(Tcis_PlayRecordResp));
        }
        break;
    case TCI_CMD_FORMATEXTSTORAGE_REQ:
        {
            printf("TCI_CMD_FORMATEXTSTORAGE_REQ\n");
            Tcis_FormatExtStorageResp formatRes;
            //TODO
            TciBackStoreEnable(0);
            //SD卡格式化
            SA_Sleep(1000*5);
            TciBackStoreEnable(1);

            formatRes.storage = 0;
            formatRes.result = 0;
            TciSendCmdResp(handle, TCI_CMD_FORMATEXTSTORAGE_RESP, (char *)&formatRes, sizeof(Tcis_FormatExtStorageResp));
            _sdc_state = 1;
            sdc_free = sdc_total;
        }
        break;
    case TCI_CMD_GET_EXTERNAL_STORAGE_REQ:
        {
            LogI("TCI_CMD_GET_EXTERNAL_STORAGE_REQ");
            Tcis_SDCapResp resp;
            resp.channel = 0;
            if(_sdc_state < 0)
                resp.total = resp.free = _sdc_state;
            else {
                resp.total = sdc_total; //MB
                resp.free = sdc_free; //MB
            }
            TciSendCmdResp(handle, TCI_CMD_GET_EXTERNAL_STORAGE_RESP, (char *)&resp, sizeof(Tcis_SDCapResp));
        }
        break;
    }
    return 0;
}
