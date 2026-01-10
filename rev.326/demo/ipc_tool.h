#ifndef __ipc_tool_h__
#define __ipc_tool_h__

#include "TgCloudApi.h"

#ifdef __cplusplus
extern "C" {
#endif

void IpcLoadConfig(const char *config_dir);
void IpcReleaseConfig();

int IpctSaveSetting(int cmd, const void *buf, int length);
int IpctLoadSetting(int cmd, void *buff, int size);
void IpctResetSetting();

const char *IpcGetOption(const char *section, const char *key);
const char *IpctGetSetting(const char *key);
int IpctGetInt(const char *key);

const char *IpctGetFeature(const char *key);
const char *IpctGetState(const char *key);

void ipc_send_pb_frame(p2phandle_t handle, int id_mt, const uint8_t *frame, int len, uint32_t ts, int isKeyFrame);
void ipc_send_stream(int channnel, int stream_or_channel, TCMEDIA tm, const uint8_t *pFrame, int length, uint32_t ts, int isKeyFrame);

void ipc_send_pb_sync(p2phandle_t handle, time_t t_real, int is_response_to_PLAY_START);

time_t TimeDay2T(const STimeDay *pTd);
void T2TimeDay(time_t t, STimeDay *pTd);

//return: nItems
int IpctLoadOsds(struct OsdItem ***pppItems);
int IpctSaveOsds(const struct OsdItem **ppItems, int nItems);

int IpctLoadPsps(PresetPointArray **ppPPA);
int IpctSavePsps(const struct PresetPointArray *pPPA);

int IpctLoadTracks(PtzTrackArray **ppPTA, int *length);
int IpctSaveTracks(const PtzTrackArray *pPTA);

#ifdef __cplusplus
}
#endif

#endif

