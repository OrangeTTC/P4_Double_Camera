/* 对讲声音播放。需要要细化
 */
#include "TgCloudApi.h"
#include "logfile.h"
#include "g711.h"
//-------------------------------------------------------------------------------
static short *pcm16;
static int __talk_inited = 0;
int on_talkback_start()
{
    printf("talkback start\n");
    if(__talk_inited) return 0;
	pcm16 = malloc(320*sizeof(short));
    __talk_inited = 1;
    return __talk_inited ? 0 : -1;
}

//TODO: 播放声音。最佳实现可能需要设备先缓存一段时间(例如200ms)再播放
int talkback(TCMEDIA at, const uint8_t *audio, int len)
{
    if(__talk_inited) {
        int i = 0, k;
		while(len) {
			int plen = len > 320 ? 320 : len;
			for(k=0; i<plen; i++)
				pcm16[k++] = alaw2linear(((uint8_t*)audio)[i]);
			//TODO: play audio
			len -= plen;
		}
    }
    return 0;
}
void on_talkback_stop()
{
    printf("talkback stop\n");
	free(pcm16);
	__talk_inited = 0;
}

