#include "platforms.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "ipc_tool.h"

time_t TimeDay2T(const STimeDay *pTd)
{
	struct tm _tm;
	_tm.tm_year = pTd->year - 1900;
	_tm.tm_mon = pTd->month - 1;
	_tm.tm_mday = pTd->day;
	_tm.tm_hour = pTd->hour;
	_tm.tm_min = pTd->minute;
	_tm.tm_sec = pTd->second;
	_tm.tm_isdst = 0;//daylight;
	return mktime(&_tm);
}

void T2TimeDay(time_t t, STimeDay *pTd)
{
	struct tm _tm;
	SA_localtime_r(&t, &_tm);
	pTd->year = _tm.tm_year + 1900;
	pTd->month = _tm.tm_mon + 1;
	pTd->day = _tm.tm_mday;
	pTd->wday = _tm.tm_wday;
	pTd->hour = _tm.tm_hour;
	pTd->minute = _tm.tm_min;
	pTd->second = _tm.tm_sec;
}


void ipc_send_pb_sync(p2phandle_t handle, time_t t_real, int is_response_to_PLAY_START)
{
    //ipc_send_pb_frame(handle, (TCMEDIA)0, (const uint8_t*)&t_real, sizeof(t_real), t_real, 0);  //实际时间同步
   //return ipc_send_pb_frame(handle, (TCMEDIA)0, NULL, 0, t_real, is_response_to_PLAY_START);  //实际时间同步
    if(is_response_to_PLAY_START)
        TciSendPbSyncFrame(handle, t_real, is_response_to_PLAY_START);
    TciSendPbSyncFrame(handle, t_real, 0);
}

//-----------------------------------------------------------------------------------------
static char config_path[128];
static char testcase_path[128];
typedef struct {
    int cmd;
    int length;
    unsigned int crc32;
} cfg_cmdhdr;

int IpctSaveSetting(int cmd, const void *buf, int length)
{
    SA_FILE *fp = SA_fopen(config_path, "r+b");
    cfg_cmdhdr hdr;

    if(fp)
    {
        int rlen;
        while(1)
        {
            if( (rlen = SA_fread(&hdr, 1, sizeof(hdr), fp)) == sizeof(hdr))
            {
                if(hdr.cmd == cmd)
                {
                    if(hdr.length != length)
                    {
                        hdr.cmd = 0;
                        SA_fseek(fp, -(sizeof(hdr)), SEEK_CUR);
                        SA_fwrite(&hdr, sizeof(hdr), 1, fp);
                    }
                    else
                    {
                        SA_fwrite(buf, 1, length, fp);
                        SA_fclose(fp);
                        return 0;
                    }
                }
                SA_fseek(fp, hdr.length, SEEK_CUR);
            }
            else
            {
                if(rlen > 0) SA_fseek(fp, -rlen, SEEK_CUR);
                break;
            }
        }
    }
    else
        fp = SA_fopen(config_path, "wb");

    if(fp)
    {
        hdr.cmd = cmd;
        hdr.length = length;
        hdr.crc32 = 0;
        SA_fwrite(&hdr, sizeof(hdr), 1, fp);
        SA_fwrite(buf, 1, length, fp);
        SA_fclose(fp);
        return 0;
    }

    return -1;
}

void IpctResetSetting()
{
    SA_remove(config_path);
}

int IpctLoadSetting(int cmd, void *buff, int size)
{
    SA_FILE *fp = SA_fopen(config_path, "rb");
    if(fp)
    {
        int rlen;
        cfg_cmdhdr hdr;
        while((rlen = SA_fread(&hdr, 1, sizeof(hdr), fp)) == sizeof(hdr))
        {
            if(hdr.cmd == cmd)
            {
                rlen = hdr.length<size?hdr.length:size;
                SA_fread(buff, 1, rlen, fp);
                SA_fclose(fp);
                return rlen;
            }
            else
                SA_fseek(fp, hdr.length, SEEK_CUR);
        }
        SA_fclose(fp);
    }
    return 0;
}

//======================================================================================
#include "ipc_simulator.h"
#if 0
#ifdef __cplusplus
extern "C" {
#endif
#include "iniparser.h"
#ifdef __cplusplus
}
#endif
static dictionary *_ini;
void IpcLoadConfig(const char *cfg_dir)
{
    if(!_ini)
    { 
        _ini = iniparser_load(testcase_path); 
    }
}
void IpcReleaseConfig()
{
    if(_ini) {
        iniparser_freedict(_ini);
        _ini = NULL;
    }
}
static const char *_GetConfig(const char *section, const char *key)
{
    if(_ini)
    {
        char seckey[96];
        sprintf(seckey, "%s:%s", section, key);
        return iniparser_getstring(_ini, seckey, NULL); 
    }
    return NULL;
}
#else
#include "inifile.h"
static char *_features, *_settings, *_states;
static char *_cfg_dir;
void IpcLoadConfig(const char *cfg_dir)
{
    _cfg_dir = strdup(cfg_dir);
    sprintf(config_path, "%s/config.dat", cfg_dir);
    sprintf(testcase_path, "%s/testcase.ini", cfg_dir);
    if(!_features && !_settings && !_states)
    {
        _features = GetProfileSection(testcase_path, "features");
        _settings = GetProfileSection(testcase_path, "setting");
        _states = GetProfileSection(testcase_path, "state");
    }
}
void IpcReleaseConfig()
{
    if(_features) { My_free(_features); _features = NULL; }
    if(_settings) { My_free(_settings); _settings = NULL; }
    if(_states) { My_free(_states); _states = NULL; }
}
static const char *__GetConfig(const char *kvs, const char *key)
{
    if(!kvs) return NULL;
    while(*kvs)
    {
        int klen = strlen(key);
        if(strncmp(key, kvs, klen) == 0 && kvs[klen] == '=')
            return kvs + klen + 1;
        kvs += strlen(kvs) + 1;
    }
    return NULL;
}

static const char *_GetConfig(const char *section, const char *key)
{
    if(strcmp(section, "features") == 0)
        return __GetConfig(_features, key);
    if(strcmp(section, "setting") == 0)
        return __GetConfig(_settings, key);
    if(strcmp(section, "state") == 0)
        return __GetConfig(_states, key);
    return NULL;
}
#endif
const char *IpcGetOption(const char *section, const char *key)
{
    return _GetConfig(section, key);
}


const char *IpctGetFeature(const char *key)
{
    return IpcGetOption("features", key);
}

const char *IpctGetState(const char *key)
{
    return IpcGetOption("state", key);
}

const char *IpctGetSetting(const char *key)
{
    return IpcGetOption("setting", key);
}

int IpctGetInt(const char *key)
{
    const char *val = IpctGetSetting(key);
    if(val) return atoi(val);
    return 0;
}


int IpctLoadOsds(struct OsdItem ***pppItems)
{
    char cfg_path[128];
    OsdItem *Items[10];
    int nItems = 0;

    *pppItems = NULL;
    sprintf(cfg_path, "%s/config.ini", _cfg_dir);
    char *osds = GetProfileSection(cfg_path, "osd");
    if(!osds) return 0;
    char *line = osds;
    while(*line) {
        int id = atoi(line);
        int type, flags, pos, len;
        struct abspos apos;
        char *ptr, *tok = strchr(line, '=') + 1; //values
        line += strlen(line) + 1;

        //line ==> id=type, flags, POS, data
        tok = strtok_r(tok, ",", &ptr); //type
        if(tok) {
            memset(&apos, 0, sizeof(apos));
            len = 0;

            type = atoi(tok);
            tok = strtok_r(NULL, ",", &ptr);
            if(tok) {
                flags = atoi(tok);
                if(flags & OSDF_ABS_POSITION) {
                    //x:y:alignment
                    char *ptrp;
                    char *tk = strtok_r(tok, ":", &ptrp);
                    apos.x = atoi(tk);
                    tk = strtok_r(NULL, ":", &ptrp);
                    if(tk) {
                        apos.y = atoi(tk);
                        tk = strtok_r(NULL, ":", &ptrp);
                        if(tk)
                            apos.alignment = atoi(tk);
                    }
                    else
                        continue;
                }
                else {
                    tok = strtok_r(NULL, ",", &ptr);
                    pos =  atoi(tok);
                }

                if(ptr)
                    len = strlen(ptr);
                struct OsdItem *item = (struct OsdItem*)My_malloc(sizeof(OsdItem) + len + 1);
                item->id = id;
                item->type = type;
                item->flags = flags;
                if(item->flags & OSDF_ABS_POSITION)
                    item->u.abspos = apos;
                else
                    item->u.pos = pos;
                item->len = len;
                strcpy(item->data, ptr);
                Items[nItems++] = item;
            }
            else
                continue;
        }
        else
            continue;
    }
    My_free(osds);

    if(nItems) {
        *pppItems = (OsdItem**)My_malloc(sizeof(void *) * nItems);
        memcpy(*pppItems, Items, sizeof(void*)*nItems);
    }
    return nItems;
}

int IpctSaveOsds(const struct OsdItem **ppItems, int nItems)
{
    char buff[1024], *s = buff;
    int i;
    for(i=0; i<nItems; i++) {
        const struct OsdItem *item = ppItems[i];
        if(item) {
            s += sprintf(s, "%d=%d,%d,", item->id, item->type, item->flags);
            if(item->flags & OSDF_ABS_POSITION)
                s += sprintf(s, "%d:%d:%d,", item->u.abspos.x,item->u.abspos.y, item->u.abspos.alignment);
            else
                s += sprintf(s, "%d,", item->u.pos);
            memcpy(s, item->data, item->len);
            s += item->len;
            *s++ = '\0';
        }
    }
    *s++ = '\0';

    char cfg_path[128];
    sprintf(cfg_path, "%s/config.ini", _cfg_dir);
    return SetProfileSection(cfg_path, "osd", buff);
}

extern int _max_psp;
extern int _max_tracks;
extern int _psp_type;
extern int _track_type;
extern int _stay_time;
int PSPITEMSIZE(int type);

int IpctLoadPsps(PresetPointArray **ppPPA)
{
    char cfg_path[128];
    PresetPointArray *pPPA = (PresetPointArray*)My_calloc(1, sizeof(PresetPointArray) + PSPITEMSIZE(_psp_type)*_max_psp);
    int nItems = 0;

    *ppPPA = NULL;
    sprintf(cfg_path, "%s/config.ini", _cfg_dir);
    char *psps = GetProfileSection(cfg_path, "psp");
    if(!psps) return 0;
    char *line = psps;
    while(*line && nItems < _max_psp) {
        char *key = line, *val = strchr(line, '='); //values
        line += strlen(line) + 1;
        *val++ = '\0';

        if(strcmp(key, "type") == 0) pPPA->type = atoi(val);
        else if(isdigit(key[0])) {
            char *params[6], *ptr;
            int n_param = 0;
            while(n_param < 6 && (params[n_param] = strtok_r(n_param?NULL:val, ",", &ptr)) )
                n_param++;

            switch(pPPA->type)
            {
            case PSP_BY_NO:
                if(n_param >= 2) {
                    //flags,num,name
                    pPPA->u.pspn[nItems].flags = strtoul(params[0], NULL, 0);
                    pPPA->u.pspn[nItems].num = atoi(params[1]);
                    if(n_param>2) strcpy(pPPA->u.pspn[nItems].name, params[2]);
                    nItems++;
                }
                break;
            case PSP_BY_NO_NONAME:
                if(n_param == 2) {
                    //flags,num
                    pPPA->u.pspn_nn[nItems].flags = strtoul(params[0], NULL, 0);
                    pPPA->u.pspn_nn[nItems].num = atoi(params[1]);
                    nItems++;
                }
                break;
            case PSP_BY_POS:
                if(n_param >= 5) {
                    //flags,num,x,y,z,name
                    pPPA->u.pspp[nItems].flags = strtoul(params[0], NULL, 0);
                    pPPA->u.pspp[nItems].num = atoi(params[1]);
                    pPPA->u.pspp[nItems].pos.x = atof(params[2]);
                    pPPA->u.pspp[nItems].pos.y = atof(params[3]);
                    pPPA->u.pspp[nItems].pos.z = atof(params[4]);
                    if(n_param > 5) strcpy(pPPA->u.pspp[nItems].name, params[5]);
                    nItems++;
                }
                break;
            case PSP_BY_POS_NONAME:
                if(n_param == 5) {
                    //flags,num,x,y,z
                    pPPA->u.pspp_nn[nItems].flags = strtoul(params[0], NULL, 0);
                    pPPA->u.pspp_nn[nItems].num = atoi(params[1]);
                    pPPA->u.pspp_nn[nItems].pos.x = atof(params[2]);
                    pPPA->u.pspp_nn[nItems].pos.y = atof(params[3]);
                    pPPA->u.pspp_nn[nItems].pos.z = atof(params[4]);
                    nItems++;
                }
                break;
            }
        }
    }

    if(nItems) {
        pPPA->n_psp = nItems;
        *ppPPA = pPPA;
    }
    else
        My_free(pPPA);
    return nItems;
}

int IpctSavePsps(const struct PresetPointArray *pPPA)
{
    char buff[1024], *s = buff;
    int i;
    s += sprintf(s, "type=%d", pPPA->type) + 1;
    for(i=0; i<pPPA->n_psp; i++) {
        if(pPPA->type == PSP_BY_NO) {
            //flags,num,name
            if((pPPA->u.pspn[i].flags & PSP_F_DISABLED) == 0)
                s += sprintf(s, "%d=0x%x,%d,%s", i+1, (int)pPPA->u.pspn[i].flags, (int)pPPA->u.pspn[i].num, pPPA->u.pspn[i].name) + 1;
        }
        if(pPPA->type == PSP_BY_NO_NONAME) {
            //flags,num
            if((pPPA->u.pspn_nn[i].flags & PSP_F_DISABLED) == 0)
                s += sprintf(s, "%d=0x%x,%d", i+1, (int)pPPA->u.pspn_nn[i].flags, (int)pPPA->u.pspn_nn[i].num) + 1;
        }
        else if(pPPA->type == PSP_BY_POS) {
            //flags,id,x,y,z,name
            if((pPPA->u.pspp[i].flags & PSP_F_DISABLED) == 0)
                s += sprintf(s, "%d=0x%x,%d,%f,%f,%f,%s", i+1, (int)pPPA->u.pspp[i].flags, (int)pPPA->u.pspp[i].num, 
                        pPPA->u.pspp[i].pos.x, pPPA->u.pspp[i].pos.y, pPPA->u.pspp[i].pos.z, pPPA->u.pspp[i].name) + 1;
        }
        else if(pPPA->type == PSP_BY_POS_NONAME) {
            //flags,id,x,y,z
            if((pPPA->u.pspp_nn[i].flags & PSP_F_DISABLED) == 0)
                s += sprintf(s, "%d=0x%x,%d,%f,%f,%f", i+1, (int)pPPA->u.pspp_nn[i].flags, (int)pPPA->u.pspp[i].num, 
                        pPPA->u.pspp_nn[i].pos.x, pPPA->u.pspp[i].pos.y, pPPA->u.pspp[i].pos.z) + 1;
        }
    }
    *s++ = '\0';

    char cfg_path[128];
    sprintf(cfg_path, "%s/config.ini", _cfg_dir);
    return SetProfileSection(cfg_path, "psp", buff);
}

const struct track* NEXTTRACK(const struct track* pt);
const struct track_noname *NEXTTRACK_NONAME(const struct track_noname* ptn);

//return: num of tracks
//        *ppPTA saves the allocated memory
//        *length length of array
int IpctLoadTracks(PtzTrackArray **ppPTA, int *length)
{
    char cfg_path[128];
    *ppPTA = NULL;
    *length = 0;

    sprintf(cfg_path, "%s/config.ini", _cfg_dir);
    char *tracks = GetProfileSection(cfg_path, "track");
    if(!tracks) {
        *length = sizeof(PtzTrackArray);
        *ppPTA = (PtzTrackArray*)calloc(*length, 1);
        (*ppPTA)->type = _track_type;
        (*ppPTA)->stay_time = _stay_time;
        return 0;
    }

    PtzTrackArray *pta = (PtzTrackArray*)malloc(1024);//sizeof(*pta) + (80+TRACKITEMSIZE(_track_type)) * _max_tracks);
    int nItems = 0;

    struct track_noname *ptn = NULL;
    struct track *pt = NULL;
    char *line = tracks, *nextl = line + strlen(line)+1;

    memset(pta, 0, sizeof(*pta));
    pta->type = _track_type;
    pta->stay_time = 5; //default
    if(_track_type == TRACK_BY_NO)
        pt = &pta->u.trck[0];
    else
        ptn = &pta->u.trck_nn[0];

    while(*line && nItems < _max_tracks)
    {
        if(strncmp("stay_time=", line, 10) == 0)
            pta->stay_time = atoi(line+10);
        else if(isdigit(*line)) {
            char *eq = strchr(line, '=');
            //int tno = atoi(line);
            char *tok = strtok(eq+1, ",");
            if(pta->type == TRACK_BY_NO) {
                pt->track_no = atoi(line);
                strcpy(pt->name, tok);
                pt->n_psp = 0;
                pt->act = 0;
                while( (tok = strtok(NULL, ",")) )
                    pt->pspn[pt->n_psp++] = atoi(tok);
                pt = (struct track*)NEXTTRACK(pt);
            }
            else {
                ptn->track_no = atoi(line);
                ptn->n_psp = 0;
                ptn->act = 0;
                while( (tok = strtok(NULL, ",")) )
                    ptn->pspn[ptn->n_psp++] = atoi(tok);
                ptn = (struct track_noname*)NEXTTRACK_NONAME(ptn);
            }
            nItems ++;
        }

        line = nextl;
        nextl += strlen(nextl) + 1;
    }

    pta->n_track = nItems;
    *ppPTA = pta;
    *length = (ptn?(char*)ptn:(char*)pt) - (char*)pta;

    return nItems;
}

int IpctSaveTracks(const PtzTrackArray *pPTA)
{
    char buff[1024], *s = buff;
    int i, j;

    const struct track_noname *ptn = &pPTA->u.trck_nn[0];
    const struct track *pt = &pPTA->u.trck[0];

    s += sprintf(s, "stay_time=%d", pPTA->stay_time) + 1;
    for(i=0; i<pPTA->n_track; i++) {
        if(pPTA->type == TRACK_BY_NO_NONAME) {
            if(ptn->act == 0) {
                s += sprintf(s, "%d=", ptn->track_no);
                for(j=0; j<ptn->n_psp; j++)
                    s += sprintf(s, ",%d", ptn->pspn[j]);
                *++s = '\0';
            }
            ptn = NEXTTRACK_NONAME(ptn);
        }
        else {
            if(pt->act == 0) {
                s += sprintf(s, "%d=%s", pt->track_no, pt->name);
                for(j=0; j<pt->n_psp; j++)
                    s += sprintf(s, ",%d", pt->pspn[j]);
                *++s = '\0';
            }
            pt = NEXTTRACK(pt);
        }
    }
    *++s = '\0';

    char cfg_path[128];
    sprintf(cfg_path, "%s/config.ini", _cfg_dir);
    return SetProfileSection(cfg_path, "track", buff);
}

