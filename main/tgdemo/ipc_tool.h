#ifndef __ipc_tool_h__
#define __ipc_tool_h__

#ifdef __cplusplus
extern "C" {
#endif

#define AUDIO_SAMPLES_PER_PACKAGE  320

struct IpcWorkParam {
#define IPCP_F_BIND_TO_USER   0x00000001  //bind to user
	uint32_t flags;

	char wifi_ssid[48];
	char wifi_key[32];

	// ...
} __PACKED__;


int IpctLoadSetting(struct IpcWorkParam*); //user's setting
int IpctSaveSetting(const struct IpcWorkParam*);
void IpctResetSetting(struct IpcWorkParam *);

struct IpcLic {
    char uuid[64];
};
int IpctLoadLicsence(struct IpcLic*); //uuid etc.
int IpctSaveLicsence(const struct IpcLic*);
void IpctResetLicsence(struct IpcLic*);


#ifdef __cplusplus
}
#endif

#endif

