/* SDK需要在FLASH中保存数据。这个文件实现了在保存、读取并校验数据的框架。
   读写FLASH的操作需要开发者填充.

   demo代码也使用了这里的实现来保存应用层的数据
*/
#include "platforms.h"
#include <stdlib.h>
#include <string.h>
#include "ipc_tool.h"
#include "logfile.h"
#include "TgCloudApi.h"
#include "tg_crc32.h"

#include "esp_err.h"
#include "esp_flash.h"
#include "esp_partition.h"

//-----------------------------------------------------------------------------------------
/* Flash 空间分配 */
enum {
    PAREA_ID_LIC = 0,
	PAREA_ID_SDK = 1,
	PAREA_ID_APP = 2
};
/* 参数文件头 */
//#define IPCPARAMF_TAG 'FMRP'
#define IPCPARAMF_TAG 'FMRX'
struct IPrmfHead {
	uint32_t tag;
	uint32_t len;  //length of data
	uint32_t crc32;
};
#define HDR_SIZE sizeof(struct IPrmfHead)

extern uint32_t calc_crc32(uint32_t init, const void *p, int size);

#if 0
#define SEC_SIZE 250
struct FlashSpc {
	uint8_t area_id;
	uint8_t blk_cnt;
	uint16_t blk_start;  //vm index
};
struct FlashSpc _flsh_tbl[] = {
    { PAREA_ID_LIC, 1, 10 },
	{ PAREA_ID_SDK, 8, 11 },
	{ PAREA_ID_APP, 8, 19 }
};
#else
#define SEC_SIZE 4096
struct FlashSpc {
	uint16_t area_id;
	uint16_t blk_cnt;
	uint32_t blk_start;  //start address of a sector
};
struct FlashSpc _flsh_tbl[] = {
    { PAREA_ID_LIC, 1, 0x1F0000 },
	{ PAREA_ID_SDK, 1, 0x1F1000 },
	{ PAREA_ID_APP, 1, 0x1F2000 }
};
#endif

static bool s_flash_layout_inited = false;
static uint32_t s_params_base = 0;

static uint32_t align_down_u32(uint32_t value, uint32_t align)
{
    return value & ~(align - 1);
}

static esp_err_t ipct_init_flash_layout(void)
{
    if(s_flash_layout_inited) return ESP_OK;

    uint32_t flash_size = 0;
    esp_err_t err = esp_flash_get_size(esp_flash_default_chip, &flash_size);
    if(err != ESP_OK) {
        _err("esp_flash_get_size failed: %s\n", esp_err_to_name(err));
        return err;
    }

    const uint32_t total = 3 * SEC_SIZE;
    if(flash_size < total) {
        _err("flash size(0x%x) too small for params\n", flash_size);
        return ESP_ERR_INVALID_SIZE;
    }

    // Place 3 sectors at the very end of flash.
    uint32_t base = align_down_u32(flash_size - total, SEC_SIZE);

    // Safety check: ensure base does not overlap any partition.
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, NULL);
    while(it) {
        const esp_partition_t *p = esp_partition_get(it);
        if(p) {
            uint32_t end = p->address + p->size;
            if(end > base) {
                _err("param area overlaps partition '%s' (end=0x%x base=0x%x)\n", p->label, end, base);
                esp_partition_iterator_release(it);
                return ESP_ERR_INVALID_STATE;
            }
        }
        it = esp_partition_next(it);
    }

    _flsh_tbl[PAREA_ID_LIC].blk_start = base;
    _flsh_tbl[PAREA_ID_SDK].blk_start = base + SEC_SIZE;
    _flsh_tbl[PAREA_ID_APP].blk_start = base + 2 * SEC_SIZE;

    s_params_base = base;
    s_flash_layout_inited = true;
    return ESP_OK;
}

static uint32_t ipct_translate_addr(uint32_t address)
{
    // Legacy hard-coded addresses in this repo were inside the app partition.
    // Keep compatibility by remapping that legacy range onto our safe param area.
    const uint32_t legacy_base = 0x1F0000;
    const uint32_t legacy_total = 3 * SEC_SIZE;
    if(s_params_base && address >= legacy_base && address < (legacy_base + legacy_total)) {
        return s_params_base + (address - legacy_base);
    }
    return address;
}


int read_flash(int address, int size, uint8_t *buff)
{
    if(!buff || size <= 0 || address < 0) return -1;
    if(ipct_init_flash_layout() != ESP_OK) return -1;

    uint32_t addr = ipct_translate_addr((uint32_t)address);
    esp_err_t err = esp_flash_read(esp_flash_default_chip, buff, addr, (uint32_t)size);
    if(err != ESP_OK) {
        _err("esp_flash_read(addr=0x%x size=%d) failed: %s\n", addr, size, esp_err_to_name(err));
        return -1;
    }
    return size;
}
int write_flash(int address, const uint8_t *buff, int len)
{
    if(!buff || len <= 0 || address < 0) return -1;
    if(ipct_init_flash_layout() != ESP_OK) return -1;

    uint32_t addr = ipct_translate_addr((uint32_t)address);

    // esp_flash_write requires 4-byte aligned address/length.
    if((addr & 3) || (len & 3)) {
        _err("write_flash: unaligned addr=0x%x len=%d\n", addr, len);
        return -1;
    }

    // Erase affected sectors before writing.
    uint32_t erase_start = align_down_u32(addr, SEC_SIZE);
    uint32_t erase_end = align_down_u32(addr + (uint32_t)len + (SEC_SIZE - 1), SEC_SIZE);
    uint32_t erase_size = erase_end - erase_start;

    esp_err_t err = esp_flash_erase_region(esp_flash_default_chip, erase_start, erase_size);
    if(err != ESP_OK) {
        _err("esp_flash_erase_region(addr=0x%x size=0x%x) failed: %s\n", erase_start, erase_size, esp_err_to_name(err));
        return -1;
    }

    err = esp_flash_write(esp_flash_default_chip, buff, addr, (uint32_t)len);
    if(err != ESP_OK) {
        _err("esp_flash_write(addr=0x%x len=%d) failed: %s\n", addr, len, esp_err_to_name(err));
        return -1;
    }
    return len;
}
/* return: >0 实际复制出的字节数
           <=0 无数据或数据校验错
*/
static int paramf_read(int which, void *out, int size)
{
    uint8_t *sec = (uint8_t*)malloc(SEC_SIZE);
    uint32_t crc32 = 0;
    int byts_copied = 0, i, ret = -1;
    struct IPrmfHead hdr;


    for(i=0; i<_flsh_tbl[which].blk_cnt; i++) {
        if(read_flash(_flsh_tbl[which].blk_start + i*SEC_SIZE, SEC_SIZE, sec) < 0) {
            _err("read_flash(addr=0x%x) failed\n", _flsh_tbl[which].blk_start + i*SEC_SIZE);
			goto out;
        }
//printf("paramf_read: addr=0x%x\n", _flsh_tbl[which].blk_start + i*SEC_SIZE);

        int sec_dlen;
        if(i == 0) {
            memcpy(&hdr, sec, sizeof(hdr));
            if(hdr.tag != IPCPARAMF_TAG || !hdr.len || hdr.len > _flsh_tbl[which].blk_cnt*SEC_SIZE-HDR_SIZE) {
                _err("file %d: invalid header\n", which);
				goto out;
            }
            sec_dlen = hdr.len > (SEC_SIZE - HDR_SIZE) ? (SEC_SIZE - HDR_SIZE) : hdr.len;
            crc32 = calc_crc32(0, sec+HDR_SIZE, sec_dlen);
        }
        else {
            sec_dlen = hdr.len > SEC_SIZE ? SEC_SIZE : hdr.len;
            crc32 = calc_crc32(crc32, sec, sec_dlen);
        }
        hdr.len -= sec_dlen;

        if(sec_dlen && byts_copied < size) {
            int byt_cp = size - byts_copied;
            if(byt_cp > sec_dlen) byt_cp = sec_dlen;
            memcpy((char*)out + byts_copied, sec+HDR_SIZE, byt_cp);
            byts_copied += byt_cp;
        }

        if(!hdr.len) {
            if(crc32 != hdr.crc32) {
                _err("file %d: verify failed\n", which);
				goto out;
            }
            break;
        }
    }
	ret = byts_copied;

out:
	free(sec);
	return ret;
}

static int paramf_write(int which, const void *_data, int size)
{
    if(size > _flsh_tbl[which].blk_cnt * SEC_SIZE - HDR_SIZE) {
        _err("file %d: size(%d) is too big\n", which, size);
        return -1;
    }

    uint8_t *sec = (uint8_t*)malloc(SEC_SIZE);
    struct IPrmfHead *hdr = (struct IPrmfHead*)sec;
    int total_wrt = 0, i;
    char *data = (char*)_data;

	hdr->tag = IPCPARAMF_TAG;
	hdr->len = size;
	hdr->crc32 = calc_crc32(0, data, size);
    for(i=0; i<_flsh_tbl[which].blk_cnt; i++) {
        int byt_cp, valid_byts=0;
        if(i==0) {
            byt_cp = size>(SEC_SIZE-HDR_SIZE) ? (SEC_SIZE-HDR_SIZE) : size;
            memcpy(sec + HDR_SIZE, data, byt_cp);
            valid_byts = HDR_SIZE + byt_cp;
            memset(sec+HDR_SIZE+byt_cp, 0, SEC_SIZE-HDR_SIZE-byt_cp);
        }
        else {
            byt_cp = size > SEC_SIZE ? SEC_SIZE : size;
            memcpy(sec, data, byt_cp);
            valid_byts = byt_cp;
            memset(sec+byt_cp, 0, SEC_SIZE-byt_cp);
        }
        //if(db_update_buffer(_flsh_tbl[which].blk_start+i, sec, SEC_SIZE) < 0) {
        uint32_t addr = _flsh_tbl[which].blk_start+i*SEC_SIZE;
		if(write_flash(addr, sec, SEC_SIZE) < 0) {
            _err("file %d: write failed\n", which);
			total_wrt = -1;
			break;
        }
        total_wrt += byt_cp;
        size -= byt_cp;
        data += byt_cp;
//printf("paramf_write: addr=0x%x \n", addr);
//put_buf(sec, valid_byts);
        if(size <= 0) break;
    }

	free(sec);
    return total_wrt;
}


int IpctLoadSetting(struct IpcWorkParam *param)
{
	memset(param, 0, sizeof(struct IpcWorkParam));
    int ret = paramf_read(PAREA_ID_APP, param, sizeof(struct IpcWorkParam));

    /*在这里设置缺省值*/

	return ret;
}

int IpctSaveSetting(const struct IpcWorkParam *param)
{
    return paramf_write(PAREA_ID_APP, param, sizeof(struct IpcWorkParam));
}

void IpctResetSetting(struct IpcWorkParam *param)
{
    memset(param, 0, sizeof(struct IpcWorkParam));
    paramf_write(PAREA_ID_APP, param, sizeof(struct IpcWorkParam));
}

int IpctLoadLicsence(struct IpcLic* lic)
{
    int ret = paramf_read(PAREA_ID_LIC, lic, sizeof(struct IpcLic));
    if(ret <= 0) memset(lic, 0, sizeof(struct IpcLic));
    return ret;
}
int IpctSaveLicsence(const struct IpcLic* lic)
{
    return paramf_write(PAREA_ID_LIC, lic, sizeof(struct IpcLic));
}
void IpctResetLicsence(struct IpcLic* lic)
{
    memset(lic, 0, sizeof(struct IpcLic));
    paramf_write(PAREA_ID_LIC, lic, sizeof(struct IpcLic));
}

//--------------------------------------------------------------------------------------
//   SDK 需要的参数读写接口
//
//#define PARAM_IN_MEM
#ifdef PARAM_IN_MEM
static int _data_len;
static uint8_t *_data;
#endif
static int alloc_and_readall(SIMPLEBUFFER *bf, int cbExtra)
{
    bf->size = 4096; //big enough to hold saved data and {cbExtra} bytes

    bf->data = (uint8_t*)malloc(bf->size);
#ifdef PARAM_IN_MEM
    if(_data) memcpy(bf->data, _data, _data_len);
    bf->len = _data_len;
#else
    bf->len = paramf_read(PAREA_ID_SDK, bf->data, bf->size);
    if(bf->len <= 0) bf->len = 0;
#endif
    return 1;
}

static int write_params(const SIMPLEBUFFER *bf)
{
#ifdef PARAM_IN_MEM
    if(_data) free(_data);
    _data = bf->data;
    _data_len = bf->len;
    bf->data = NULL;
#else
    paramf_write(PAREA_ID_SDK, bf->data, bf->len);
#endif
    return 1;
}

static void free_buff(SIMPLEBUFFER *bf)
{
    if(bf->data) free(bf->data);
}

static void remove_paramf()
{
    paramf_write(PAREA_ID_SDK, NULL, 0);
}

struct paramf_ops _sample_paramf_ops = {
    alloc_and_readall,
    write_params,
    free_buff,
    remove_paramf
};

