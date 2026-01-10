#pragma once

#include "TgCloudApi.h"
#ifdef __cplusplus
extern "C" {
#endif

enum {
    GPT_THUMBNAIL,
    GPT_MOTION,
    GPT_SOUND,
    GPT_AI_BD
};
int GetPic(int type/*GPT_xxx*/, int index, uint8_t **ppJpg, int *size);

int GetPicByName(const char *fn, uint8_t **ppJpg, int *size);

int IpcSimulatorGetShortOptions(char *opts, int size);
void IpcSimulatorPrintOptionsUsage(int select);
int IpcSimulatorProcessOption(int opt, char *optarg);

int IpcSimulatorStart(int n_chn);
void IpcSimulatorStop();
int IpcSimulatorTalkback(TCMEDIA mt, const uint8_t *audio, int len);

void IpcSimulatorSessionClose(p2phandle_t handle);
int IpcSimulatorPbStart(p2phandle_t handle, const STimeDay *t, SA_BOOL bSingleFileMode);
int IpcSimulatorPbStop(p2phandle_t handle);
int IpcSimulatorPbPause(p2phandle_t handle);
int IpcSimulatorPbContinue(p2phandle_t handle);

int IpcSimulatorGetEventList(p2phandle_t handle, const Tcis_ExListEventReq *req);
int IpcSimulatorReqIFrame(int channel, int stream);

int IpcSimulatorPbSetRate(p2phandle_t handle, int rate);

typedef int (*ONFRAMECB)(void *handle, uint32_t mt, uint32_t ts, uint8_t *frame, int length, int isKey);
int IpcSimulatorReadFile(ONFRAMECB cb, void *data);

int IpcSimulatorLoadY(unsigned char **ppY, int *width, int *height);
int IpcSimulatorSDCmd(p2phandle_t handle, int cmd, const void *buf, int size);

#ifdef __cplusplus
}
#endif
