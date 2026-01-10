#include "httpclt.h"

#define MAX_OSD_ITEMS   2

#define NEXTOSDITEM(item) (struct OsdItem*)(item->data + ((item->len + 3) & 0xfffc))
#define SIZEOFOSDITEM(item) (item->data + item->len - (char*)item)
int getCharEncoding()
{
    const char *enc = IpctGetSetting("char_encoding");
    if(enc) {
        if(strcasecmp(enc, "ascii") == 0) return CHAR_ENCODING_ASCII;
        if(strcasecmp(enc, "gbk") == 0) return CHAR_ENCODING_GBK;
        if(strcasecmp(enc, "gb2312") == 0) return CHAR_ENCODING_GB2312;
        if(strcasecmp(enc, "zh_utf8") == 0) return CHAR_ENCODING_ZH_UTF8;
    }
    return CHAR_ENCODING_GB2312;
}

static void get_osd_handler(p2phandle_t handle)
{
    Tcis_GetOsdResp *resp = (Tcis_GetOsdResp*)My_malloc(1024);
    struct OsdItem *item = &resp->items[0];
    resp->fSupportedTypes = (1<<OSDT_DATETIME) | (1<<OSDT_TEXT);
    resp->eCharEncoding = getCharEncoding();
    resp->nMaxOsdItems = MAX_OSD_ITEMS;

    struct OsdItem **ppItems;
    int nItems = IpctLoadOsds(&ppItems);
    if(nItems > 0) {
        resp->nItems = nItems;

        int i;
        for(i=0; i<nItems; i++) {
            memcpy(item, ppItems[i], SIZEOFOSDITEM(ppItems[i]));
            item = NEXTOSDITEM(item);
            My_free(ppItems[i]);
        }
        My_free(ppItems);
    }
    else {
        resp->nItems = 1;

        item->id = 0;
        item->flags = 0;
        item->type = OSDT_DATETIME;
        item->u.pos = OSDP_LEFTTOP;
        item->len = sprintf(item->data, "%s", "yyyy-mm-dd HH:MM:SS");
#if 1  //另一个TEXT 型 OsdItem, 注意 item的起始地址
        resp->nItems ++;
        item = NEXTOSDITEM(item);
        item->id = 1;
        item->flags = 0;
        item->type = OSDT_TEXT;
        item->u.pos = OSDP_RIGHTBOTTOM;
        item->len = sprintf(item->data, "Hello, \xca\xc0\xbd\xe7!"); //”Hello, 世界”  gb2321编码
#endif
        item = NEXTOSDITEM(item);
    }
    TciSendCmdResp(handle, TCI_CMD_GET_OSD_REQ, resp, (char*)item - (char*)resp);

    My_free(resp);
}

static void set_osd_handler(p2phandle_t handle, Tcis_SetOsdReq *req)
{
    struct OsdItem **ppItems, *Items[MAX_OSD_ITEMS];
    int i, j, nItems = IpctLoadOsds(&ppItems);

    for(i=0; i<nItems && i<MAX_OSD_ITEMS; i++) Items[i] = ppItems[i];
    for(; i<nItems; i++) My_free(ppItems[i]); //My_free items exceed MAX_OSD_ITEMS;
    if(ppItems) My_free(ppItems);

    struct OsdItem *item = &req->items[0];
    for(i=0; i<req->nItems; i++) {
        for(j=0; j<nItems; j++)
            if(item->id == Items[j]->id) {
                My_free(Items[j]);
                Items[j] = NULL;
                break;
            }

        if(!(item->flags & OSDF_DELETE)) {
            if(j >= nItems) {
                if(j >= MAX_OSD_ITEMS) continue;
                else nItems++;
            }
            Items[j] = (struct OsdItem*)My_malloc(SIZEOFOSDITEM(item));
            memcpy(Items[j], item, SIZEOFOSDITEM(item));
        }

        item = NEXTOSDITEM(item);
    }

    IpctSaveOsds((const struct OsdItem**)Items, nItems);
    for(i=0; i<nItems; i++) My_free(Items[i]);

    TciSendCmdRespStatus(handle, TCI_CMD_SET_OSD_REQ, 0);
}

static int polygonsSize(const MdPolygon *polygon, int nPolygons)
{
    int i, total = 0;
    for(i=0; i<nPolygons; i++) {
        int size = sizeof(polygon->nPoints) + polygon->nPoints*sizeof(TgPOINT);
        total += size;
        polygon = (const MdPolygon*)((char*)polygon + size);
    }
    return total;
}

static void get_motiondetect_handler(p2phandle_t handle)
{
    union {
        Tcis_GetMotionDetectResp resp;
        char buff[1024];
    } u;


    const char *_mdtype = IpctGetSetting("mdtype");
    const char *_support_exclude = IpctGetSetting("support_exclude");
    int exclude_flag = _support_exclude&&atoi(_support_exclude)?MD_F_SUPPORT_EXCLUDE_ZONE:0;
    int mdtype = MD_AT_RECTS;
    if(_mdtype) mdtype = atoi(_mdtype) & 0x03;
    char feature[32];
    if(_tci_cb.get_feature("MD-Capabilities", feature, sizeof(feature)) >= 0) {
        if(!strstr(feature, "Sensitivity")) {
            _err("MD-Capabilities does not support 'Sensitivity'\n");
            TciSendCmdRespStatus(handle, TCI_CMD_GETMOTIONDETECT_REQ, TCI_E_UNSUPPORTED_CMD);
        }

        if(!strstr(feature, "Zone")) {
            _warn("MD-Capabilities does not support 'Zone'\n");
            mdtype = -1;
        }
    }

    memset(&u.resp, 0, sizeof(u.resp)); //default value
    u.resp.enabled = 1;
    u.resp.sensitivity = 1;
    u.resp.flags = mdtype | exclude_flag;

    int resp_len;
#if 0
    const MdZone rect = { 0, 0, 5000, 5000 };
    u.resp.hasZone = 1;
    const struct {
        int nPoints;
        TgPOINT points[4];
    } polygon = {
        4,
        { {0,0}, {5000,0}, {5000,5000}, {0,5000} }
    };
    if(mdtype < 0) {
        u.resp.sensitivity = 0;
        u.resp.hasZone = 0;
        resp_len = (char*)&u.resp.u - u.buff;
    }
    else if(mdtype == MD_AT_RECTS) {
        u.resp.flags = MD_AT_RECTS | exclude_flag;
        u.resp.u.mz.nZones = 1;
        u.resp.u.mz.zones[0] = rect;
        resp_len = (char*)(&u.resp.u.mz.zones[0] + u.resp.u.mz.nZones) - u.buff;
    }
    else if(mdtype == MD_AT_POLYGON) {
        u.resp.flags = MD_AT_POLYGON | exclude_flag;
        u.resp.u.mp.nPolygons = 1;
        memcpy(u.resp.u.mp.polygons, &polygon, sizeof(polygon));
        resp_len = (char*)&u.resp.u.mp.polygons[0] + polygonsSize(&u.resp.u.mp.polygons[0], u.resp.u.mp.nPolygons) - u.buff;
    }
    else if(mdtype == MD_AT_RECTSWITHPOLYGON) {
        u.resp.flags = MD_AT_RECTSWITHPOLYGON | exclude_flag;
        u.resp.u.zp.mz.nZones = 1;
        u.resp.u.zp.mz.zones[0] = rect;
        struct Fake_MdPolygonVLA *o = (struct Fake_MdPolygonVLA*)(&u.resp.u.zp.mz.zones[0] + 1);  //指向多边形个数  nPolygons
        o->nPolygons = 1;
        memcpy(&o->polygons[0], &polygon, sizeof(polygon));
        resp_len = (char*)&o->polygons[0] + polygonsSize(&o->polygons[0], o->nPolygons) - u.buff;
    }
#else
    u.resp.hasZone = 0;
    resp_len = (char*)&u.resp.u - u.buff;
#endif
    _dbg_bin("motiondet resp:", &u.resp, resp_len);
    TciSendCmdResp(handle, TCI_CMD_GETMOTIONDETECT_REQ, (char*)&u.resp, resp_len);
}
//-------------------------------------------------------------------------
static void printMdZones(const MdZone *zones, int nZones)
{
    int i;
    printf("\tnZones: %d\n", nZones);
    for(i=0; i<nZones; i++) {
        const MdZone *z = &zones[i];
        printf("\t\t<%d,%d>-<%d,%d>\n", z->left, z->top, z->left+z->width, z->top+z->height);
    }
}
static void printMdPolygons(const struct MdPolygon *polygons, int nPolygons)
{
    printf("\tnPolygons: %d\n", nPolygons); 
    int i, j;
    const MdPolygon *polygon = &polygons[0];
    for(i=0; i<nPolygons; i++) {
        for(j=0; j<polygon->nPoints; j++)
            printf("%c<%d,%d>", i==0?' ':',', polygon->points[j].x, polygon->points[j].y);
        printf("\n");
        polygon = (MdPolygon*)((char*)polygon + sizeof(int) + sizeof(TgPOINT)*polygon->nPoints);
    }
}
static void set_motiondetect_handler(p2phandle_t handle, Tcis_SetMotionDetectReq *req)
{
    printf("motion detection setting:\n");
    printf("\tenabled: %d\n", req->enabled);
    const char *_support_exclude = IpctGetSetting("support_exclude");
    int exclude_flag = _support_exclude&&atoi(_support_exclude)?MD_F_SUPPORT_EXCLUDE_ZONE:0;
    req->flags |= exclude_flag;
    if(req->enabled) {
        printf("\tflags: 0x%x\n\tsensitivity: %d\n\thasZone: %d\n\texcludeZone: %d\n", req->flags, req->sensitivity, req->hasZone, req->excludeZone);

        if(req->hasZone) {
            struct Fake_MdPolygonVLA *fzp;
            switch(req->flags&0x03)
            {
            case 0: 
                printMdZones(req->u.mz.zones, req->u.mz.nZones);
                break;
            case 1: 
                printMdPolygons(req->u.mp.polygons, req->u.mp.nPolygons);
                break;
            case 2: 
                printMdZones(req->u.zp.mz.zones, req->u.zp.mz.nZones);
                fzp = (struct Fake_MdPolygonVLA*)((char*)&req->u.zp.mz + sizeof(short) + sizeof(MdZone)*req->u.zp.mz.nZones);
                printMdPolygons(fzp->polygons, fzp->nPolygons);
                break;
            }
        }
    }

    Tcis_SetMotionDetectResp resp;
    memset(&resp, 0, sizeof(resp));
    resp.result = 0;
    TciSendCmdResp(handle, TCI_CMD_SETMOTIONDETECT_REQ, (char*)&resp,sizeof(resp));
}

void Test_get_osd()
{
    get_osd_handler(NULL);
}

void Test_set_osd()
{
    union {
        char buff[1024];
        Tcis_SetOsdReq req;
    }u;
    u.req.channel = 0;
    u.req.nItems = 2;
    struct OsdItem *item = &u.req.items[0];
    item->id = 0;
    item->flags = 0;
    item->type = OSDT_DATETIME;
    item->u.pos = 1;
    item->len = sprintf(item->data, "yyyy-MM-dd hh:mm:ss");

    item = NEXTOSDITEM(item);
    item->id = 1;
    item->flags = 0;
    item->type = OSDT_TEXT;
    item->u.pos = 0;
    item->len = sprintf(item->data, "abcdefg");
    
    set_osd_handler(NULL, &u.req);

    item->len = sprintf(item->data, "ABCDE23423424");
    set_osd_handler(NULL, &u.req);

    item->flags = OSDF_DELETE;
    set_osd_handler(NULL, &u.req);

}

//----------------------------------------------------------------------------------
static void printPresetPointsArray( const PresetPointArray *pPPA )
{
    int i;
    printf("PSP type: %s; Number of PSP: %d\n", 
            pPPA->type==PSP_BY_NO?"PSP_BY_NO":
            pPPA->type==PSP_BY_POS?"PSP_BY_POS":
            pPPA->type==PSP_BY_NO_NONAME?"PSP_BY_NO_NONAME":
            pPPA->type==PSP_BY_POS_NONAME?"PSP_BY_POS_NONAME":"Error", pPPA->n_psp); 
    for(i=0; i<pPPA->n_psp; i++) {
        switch(pPPA->type)
        {
        case PSP_BY_NO:
            printf("%d: 0x%x, %s\n", (int)pPPA->u.pspn[i].num, (int)pPPA->u.pspn[i].flags, pPPA->u.pspn[i].name);
            break;
        case PSP_BY_NO_NONAME:
            printf("%d: 0x%x\n", (int)pPPA->u.pspn_nn[i].num, (int)pPPA->u.pspn_nn[i].flags);
            break;
        case PSP_BY_POS:
            printf("%d: 0x%x, <%f,%f,%f>, %s\n", (int)pPPA->u.pspp[i].num, (int)pPPA->u.pspp[i].flags, 
                    pPPA->u.pspp[i].pos.x, pPPA->u.pspp[i].pos.y, pPPA->u.pspp[i].pos.z,
                    pPPA->u.pspp[i].name); 
            break;
        case PSP_BY_POS_NONAME:
            printf("%d: 0x%x, <%f,%f,%f>\n", (int)pPPA->u.pspp_nn[i].num, (int)pPPA->u.pspp_nn[i].flags, 
                    pPPA->u.pspp_nn[i].pos.x, pPPA->u.pspp_nn[i].pos.y, pPPA->u.pspp_nn[i].pos.z);
            break;
        }
    }
}

/* 设备端的配置 */
int _psp_type = PSP_BY_NO;
int _max_psp = 10;
int _track_type = TRACK_BY_NO;
int _max_tracks = 4;
int _stay_time = 5;
uint16_t _active_track = 0;

void LoadSettings()
{
    _psp_type = IpctGetInt("psp_type");
    _max_psp = IpctGetInt("max_psp");
    _track_type = IpctGetInt("track_type");
    _max_tracks = IpctGetInt("max_tracks");
    if(_psp_type <= 0) _psp_type = PSP_BY_NO;
    if(_max_psp <= 0) _max_psp = 10;
    if(_track_type <= 0) _track_type = TRACK_BY_NO_NONAME;
    if(_max_tracks <= 0) _max_tracks = 4;
}

int PSPITEMSIZE(int type) {
    return (type == PSP_BY_NO ? sizeof(struct psp_by_no) :
                    type == PSP_BY_NO_NONAME ? sizeof(struct pspn_noname) :
                    type == PSP_BY_POS ? sizeof(struct psp_by_pos) :
                        sizeof(struct pspp_noname));
}

int TRACKITEMSIZE(int track_type)
{
    return track_type == TRACK_BY_NO ? sizeof(struct track) : sizeof(struct track_noname);
}


const struct track* NEXTTRACK(const struct track* pt)
{
    return (const struct track*)((char*)pt + sizeof(struct track) + sizeof(uint16_t)*pt->n_psp);
}
int SIZEOFTRACK(const struct track *pt)
{
    return (const char*)NEXTTRACK(pt) - (const char*)pt;
}
const struct track_noname *NEXTTRACK_NONAME(const struct track_noname* ptn)
{
    return (const struct track_noname*)((const char*)ptn + sizeof(struct track_noname) + sizeof(uint16_t) * ptn->n_psp);
}
int SIZEOFTRACKNN(struct track_noname *ptn)
{
    return (const char*)NEXTTRACK_NONAME(ptn) - (const char*)ptn;
}

static void get_psp_handler(p2phandle_t handle, Tcis_GetPresetPointsReq *req)
{
    Tcis_GetPresetPointsResp *resp = (Tcis_GetPresetPointsResp*)My_malloc(1024);
    if(req->flags == 0) { //返回所有预置位
        PresetPointArray *pPPA = NULL;
        if(IpctLoadPsps(&pPPA) > 0) {
            TciSendCmdResp(handle, TCI_CMD_GET_PSP, pPPA, 
                    sizeof(*pPPA) + pPPA->n_psp*PSPITEMSIZE(pPPA->type));
            My_free(pPPA);
        }
        else
#if 1
        {
            PresetPointArray ppa;
            memset(&ppa, 0, sizeof(ppa));
            ppa.type = _psp_type;
            TciSendCmdResp(handle, TCI_CMD_GET_PSP, &ppa, sizeof(ppa));
        }
#else
        { //双目变焦相机的切换位置
            PresetPointArray *pspa = &resp->u.pspa;
            pspa->type = PSP_BY_POS;
            pspa->n_psp = 2;
            memset(pspa->u.pspp, 0, sizeof(struct psp_by_pos)*2);
            pspa->u.pspp[0].flags = pspa->u.pspp[1].flags = PSP_F_ZOOMONLY | PSP_F_SHORTCUT | PSP_F_CANNOT_DELETE;
            pspa->u.pspp[0].pos.x = pspa->u.pspp[0].pos.y = pspa->u.pspp[1].pos.x = pspa->u.pspp[1].pos.y = -1;
            pspa->u.pspp[0].pos.z = 0.1;
            pspa->u.pspp[1].pos.z = 0.8;
            /* 变焦切换位置num暂时固定为0 */
            pspa->u.pspp[0].num = 0;
            pspa->u.pspp[1].num = 0;
            IpctSavePsps(pspa);
        
            TciSendCmdResp(handle, TCI_CMD_GET_PSP, pspa, sizeof(*pspa) + pspa->n_psp*sizeof(struct psp_by_pos));
        }
#endif
    }
    else if(req->flags == 1) { //返回预置位能力
        struct psp_cap *pcap = &resp->u.psp_cap;
        pcap->cbSize = sizeof(struct psp_cap);
        pcap->max_psp = _max_psp;
        pcap->type = _psp_type;
        pcap->flags = 0x01;  //预置位保存到设备端
        pcap->channel = req->channel;

        printf("PSP capability: max_psp=%d, type=%d, %s save to device\n", pcap->max_psp, pcap->type, pcap->flags?"":"don't ");
        TciSendCmdResp(handle, TCI_CMD_GET_PSP, pcap, sizeof(*pcap));
    }
    else
        TciSendCmdRespStatus(handle, TCI_CMD_GET_PSP, TCI_E_INVALID_PARAM);
    My_free(resp);
}

static void set_psp_handler(p2phandle_t handle, Tcis_SetPresetPointsReq *req)
{
    if(req->pspa.type != _psp_type) {
        _err("Unmathced psp type !, type=%d, expect %d\n", req->pspa.type, _psp_type);
        TciSendCmdRespStatus(handle, TCI_CMD_SET_PSP, TCI_E_INVALID_PARAM);
        return;
    }

    PresetPointArray *tmp;
    PresetPointArray *pPPA = (PresetPointArray*)My_malloc(1024);
    if(IpctLoadPsps(&tmp) > 0) {
        memcpy(pPPA, tmp, sizeof(*tmp) + tmp->n_psp * PSPITEMSIZE(tmp->type));
        My_free(tmp);
    }
    else
        pPPA->n_psp = 0;

    pPPA->type = _psp_type;

    int i, j;
    switch(_psp_type)
    {
    case PSP_BY_NO:
        for(i=0; i<req->pspa.n_psp; i++) { //一般请求里只有一条记录
            for(j=0; j<pPPA->n_psp; j++) {
                if(pPPA->u.pspn[j].num == req->pspa.u.pspn[i].num && pPPA->u.pspn[j].num != 0) {
                    if(req->pspa.u.pspn[i].flags & PSP_F_DISABLED) {
                        pPPA->u.pspn[j].flags |= PSP_F_DISABLED;
                        //
                        // DeletePspOfExternalPTZ(req->pspa.u.pspn[i].num);
                        //
                    }
                    else 
                        //可以改名字
                        strcpy(pPPA->u.pspn[j].name, req->pspa.u.pspn[i].name);
                    break;
                }
            }
            if(j >= pPPA->n_psp) {
                memcpy(&pPPA->u.pspn[pPPA->n_psp++], &req->pspa.u.pspn[i], sizeof(struct psp_by_no));
                //
                // SetPspOfExternalPTZ(req->pspa.u.pspn[i].num);
                //
            }
        }
        break;
    case PSP_BY_NO_NONAME:
        for(i=0; i<req->pspa.n_psp; i++) { //一般请求里只有一条记录
            for(j=0; j<pPPA->n_psp; j++) {
                if(pPPA->u.pspn_nn[j].num == req->pspa.u.pspn_nn[i].num && pPPA->u.pspn_nn[j].num != 0) {
                    if(req->pspa.u.pspn_nn[i].flags & PSP_F_DISABLED) {
                        pPPA->u.pspn_nn[j].flags |= PSP_F_DISABLED;
                        //
                        // DeletePspOfExternalPTZ(req->pspa.u.pspn_nn[i].num);
                        //
                    }
                    break;
                }
            }
            if(j >= pPPA->n_psp) {
                memcpy(&pPPA->u.pspn_nn[pPPA->n_psp++], &req->pspa.u.pspn_nn[i], sizeof(struct pspn_noname));
                //
                // SetPspOfExternalPTZ(req->pspa.u.pspn_nn[i].num);
                //
            }
        }
        break;
    case PSP_BY_POS:
        for(i=0; i<req->pspa.n_psp; i++) { //一般请求里只有一条记录
            for(j=0; j<pPPA->n_psp; j++) {
                if(pPPA->u.pspp[j].num == req->pspa.u.pspp[i].num && pPPA->u.pspp[j].num != 0) {
                    if(req->pspa.u.pspp[i].flags & PSP_F_DISABLED)
                        pPPA->u.pspp[j].flags |= PSP_F_DISABLED;
                    else
                        memcpy(&pPPA->u.pspp[j], &req->pspa.u.pspp[i], sizeof(struct psp_by_pos));
                    break;
                }
            }
            if(j >= pPPA->n_psp)
                memcpy(&pPPA->u.pspp[pPPA->n_psp++], &req->pspa.u.pspp[i], sizeof(struct psp_by_pos));
        }
        break;
    case PSP_BY_POS_NONAME:
        for(i=0; i<req->pspa.n_psp; i++) { //一般请求里只有一条记录
            for(j=0; j<pPPA->n_psp; j++) {
                if(pPPA->u.pspp_nn[j].num == req->pspa.u.pspp_nn[i].num && pPPA->u.pspp_nn[j].num != 0) {
                    if(req->pspa.u.pspp[i].flags & PSP_F_DISABLED)
                        pPPA->u.pspp_nn[j].flags |= PSP_F_DISABLED;
                    else
                        memcpy(&pPPA->u.pspp_nn[j], &req->pspa.u.pspp_nn[i], sizeof(struct pspp_noname));
                    break;
                }
            }
            if(j >= pPPA->n_psp)
                memcpy(&pPPA->u.pspp_nn[pPPA->n_psp++], &req->pspa.u.pspp_nn[i], sizeof(struct pspp_noname));
        }
        break;
    }
    IpctSavePsps( pPPA );
    printPresetPointsArray( pPPA );
    My_free(pPPA);

    TciSendCmdRespStatus(handle, TCI_CMD_SET_PSP, 0);
}
static void printPtzTrackArray( const char *title, const PtzTrackArray *pPTA )
{
    printf(">>> %s: type:%d, stay_time:%d, %d tracks\n", title, pPTA->type, pPTA->stay_time, pPTA->n_track);
    int i, j;
    const struct track *pt;
    const struct track_noname *ptn;

    pt = &pPTA->u.trck[0];
    ptn = &pPTA->u.trck_nn[0];
    for(i=0; i<pPTA->n_track; i++) {
        if(pPTA->type == TRACK_BY_NO) {
            printf("%c %d. [%s] ", pt->act?'-':' ', pt->track_no, pt->name);
            for(j=0; j<pt->n_psp; j++)
                printf(j==0?"%d":"-%d", pt->pspn[j]);
            printf("\n");
            pt = NEXTTRACK(pt);
        }
        else {
            printf("%c %d.  ", ptn->act?'-':' ', ptn->track_no);
            for(j=0; j<ptn->n_psp; j++)
                printf(j==0?"%d":"-%d", ptn->pspn[j]);
            printf("\n");
            ptn = NEXTTRACK_NONAME(ptn);
        }
    }
    printf("\n");
}

void get_ptz_track_handler(p2phandle_t handle, const Tcis_GetPtzTrackReq *req)
{
    if(req->flags == 1) {
        Tcis_GetPtzTrackResp resp;
        resp.resp_type = 1;
        resp.channel = req->channel;
        resp.u.cruise_cap.max_tracks = _max_tracks;
        resp.u.cruise_cap.type = _psp_type;
        TciSendCmdResp(handle, TCI_CMD_GET_PTZ_TRACK, &resp, sizeof(resp));
    }
    else {
        PtzTrackArray *pPta;
        int len;
        IpctLoadTracks(&pPta, &len);
        Tcis_GetPtzTrackResp *resp = (Tcis_GetPtzTrackResp*)malloc(len + 4);
        resp->resp_type = 0;
        resp->channel = req->channel;
        memcpy(&resp->u, pPta, len);
        resp->u.pta.active_track = _active_track;
        TciSendCmdResp(handle, TCI_CMD_GET_PTZ_TRACK, resp, len+4);
        free(pPta);
        free(resp);
    }
}
void  set_ptz_track_handler(p2phandle_t handle, const Tcis_SetPtzTrackReq *req)
{
    if(req->pta.type != _track_type) {
        _err("Unmathced track type ! type=%d, expect %d\n", req->pta.type, _track_type);
        TciSendCmdRespStatus(handle, TCI_CMD_SET_PTZ_TRACK, TCI_E_INVALID_PARAM);
        return;
    }

    printPtzTrackArray("Request Array: ", &req->pta);

    PtzTrackArray *pPta, *pPtaN;
    int len, i, j;
    int nTracks = IpctLoadTracks(&pPta, &len);
    printPtzTrackArray("Loaded Array: ", pPta);
    if(_track_type == TRACK_BY_NO) {
        struct track *se, *st;
        const struct track *sr;
        se = nTracks?&pPta->u.trck[0]:NULL;
        pPtaN = (PtzTrackArray*)malloc(1024);
        st = &pPtaN->u.trck[0];
        _stay_time = pPtaN->stay_time = req->pta.stay_time;
        pPtaN->active_track = 0;
        pPtaN->n_track = 0;
        pPtaN->type = _track_type;

        for(i=0; i<nTracks; i++) {
            sr = &req->pta.u.trck[0];
            int edit = 0;
            for(j=0; j<req->pta.n_track; j++) {
                if(se->track_no == sr->track_no) {
                    se->act = sr->act;
                    edit = 1;
                    break;
                }
                sr = NEXTTRACK(sr);
            }
            if(!(se->act & 1)) {//!delete
                if(edit) {//copy new item
                    memcpy(st, sr, (char*)NEXTTRACK(sr) - (char*)sr);
                    ((struct track*)sr)->act = -1; //已处理
                }
                else //copy existed track
                    memcpy(st, se, (char*)NEXTTRACK(se) - (char*)se);
                pPtaN->n_track++;
                st = NEXTTRACK(st);
            }
            se = NEXTTRACK(se);
        }

        sr = &req->pta.u.trck[0];
        for(j=0; j<req->pta.n_track && pPtaN->n_track < _max_tracks; j++) {
            if(sr->act == 0) {//请求中未处理的
                memcpy(st, sr, SIZEOFTRACK(sr));
                st = NEXTTRACK(st);
                pPtaN->n_track++;
            }
            sr = NEXTTRACK(sr);
        }

        IpctSaveTracks(pPtaN);
        free(pPtaN);
        free(pPta);
    }
    else { //noname
        struct track_noname *se, *st;
        const struct track_noname *sr;
        se = nTracks?&pPta->u.trck_nn[0]:NULL;
        sr = &req->pta.u.trck_nn[0];
        pPtaN = (PtzTrackArray*)malloc(2048);
        st = &pPtaN->u.trck_nn[0];
        _stay_time = pPtaN->stay_time = req->pta.stay_time;
        pPtaN->active_track = 0;
        pPtaN->n_track = 0;
        pPtaN->type = _track_type;

        for(i=0; i<nTracks; i++) {
            sr = &req->pta.u.trck_nn[0];
            int edit = 0;
            for(j=0; j<req->pta.n_track; j++) {
                if(se->track_no == sr->track_no) {
                    se->act = sr->act;
                    edit = 1;
                    break;
                }
                sr = NEXTTRACK_NONAME(sr);
            }
            if(!(se->act & 1)) {//!delete
                if(edit) {//copy new item
                    memcpy(st, sr, SIZEOFTRACKNN(sr));
                    ((struct track_noname*)sr)->act = -1; //已处理
                }
                else //copy existed track
                    memcpy(st, se, SIZEOFTRACKNN(se));
                pPtaN->n_track++;
                st = NEXTTRACK_NONAME(st);
            }
            se = NEXTTRACK_NONAME(se);
        }

        sr = &req->pta.u.trck_nn[0];
        for(j=0; j<req->pta.n_track && pPtaN->n_track < _max_tracks; j++) {
            if(sr->act == 0) {//请求中未处理的
                memcpy(st, sr, SIZEOFTRACKNN(sr));
                st = NEXTTRACK_NONAME(st);
                pPtaN->n_track++;
            }
            sr = NEXTTRACK_NONAME(sr);
        }

        printPtzTrackArray("The Result Array: ", pPtaN);
        IpctSaveTracks(pPtaN);
        free(pPtaN);
        free(pPta);
    }
    TciSendCmdRespStatus(handle, TCI_CMD_SET_PTZ_TRACK, 0);
}

void Test_get_psp()
{
    Tcis_GetPresetPointsReq req;
    memset(&req, 0, sizeof(req));
    req.flags = 1;
    get_psp_handler(NULL, &req);
    req.flags = 0;
    get_psp_handler(NULL, &req);
}

void Test_set_psp_bypos()
{
    Tcis_SetPresetPointsReq *req = (Tcis_SetPresetPointsReq*)malloc(1024);
    PresetPointArray *pspa = &req->pspa;
    req->channel = 0;
    pspa->type = PSP_BY_POS;
    pspa->n_psp = 2;
    memset(pspa->u.pspp, 0, sizeof(struct psp_by_pos)*2);
    pspa->u.pspp[0].flags = 0;//PSP_F_DISABLED;
    pspa->u.pspp[0].num = 3;
    pspa->u.pspp[0].pos.x = 0.5;
    pspa->u.pspp[0].pos.y = 0.5;
    pspa->u.pspp[0].pos.z = 0.1;
    strcpy(pspa->u.pspp[0].name, "psp3");
    /* 新的固件要给变焦切换位置设置一个编号 */
    pspa->u.pspp[1].flags = 0;
    pspa->u.pspp[1].num = 4;
    pspa->u.pspp[1].pos.x = 0.8;
    pspa->u.pspp[1].pos.y = 0.2;
    pspa->u.pspp[1].pos.z = -1.0;
    strcpy(pspa->u.pspp[1].name, "psp4");
    set_psp_handler(NULL, req);
    My_free(req);
}
void Test_set_psp_byno_noname()
{
    Tcis_SetPresetPointsReq *req = (Tcis_SetPresetPointsReq*)malloc(1024);
    PresetPointArray *pspa = &req->pspa;
    req->channel = 0;
    pspa->type = PSP_BY_NO_NONAME;
    pspa->n_psp = 2;
    memset(pspa->u.pspn_nn, 0, sizeof(struct pspn_noname)*2);
    pspa->u.pspn_nn[0].flags = 0;//PSP_F_DISABLED;
    pspa->u.pspn_nn[0].num = 3;
    pspa->u.pspn_nn[1].flags = 0;
    pspa->u.pspn_nn[1].num = 4;
    set_psp_handler(NULL, req);
    My_free(req);
}
void Test_set_psp()
{
    switch(_psp_type)
    {
    case PSP_BY_POS: Test_set_psp_bypos(); break;
    case PSP_BY_NO_NONAME: Test_set_psp_byno_noname(); break;
    }
}
void Test_set_track_bypos()
{
    Tcis_SetPtzTrackReq *req = (Tcis_SetPtzTrackReq*)malloc(1024);
    PtzTrackArray *pta = &req->pta;
    struct track *trck = &pta->u.trck[0];
    req->channel = 0;
    pta->type = TRACK_BY_NO;
    pta->n_track = 2;
    pta->stay_time = _stay_time;
    pta->active_track = 0;
    trck->track_no = 1;
    strcpy(trck->name, "track 1");
    trck->act = 0;
    trck->n_psp = 3;
    trck->pspn[0] = 1;
    trck->pspn[1] = 2;
    trck->pspn[2] = 3;

    trck = (struct trck*)NEXTTRACK(trck);
    trck->track_no = 2;
    strcpy(trck->name, "track 2");
    trck->act = 0;
    trck->n_psp = 2;
    trck->pspn[0] = 1;
    trck->pspn[1] = 5;

    set_ptz_track_handler(NULL, req);
    My_free(req);
}

void Test_get_track()
{
    PtzTrackArray *pPta;
    int len;
    int nTracks = IpctLoadTracks(&pPta, &len);
    printPtzTrackArray("The saved ptz track:", pPta);
    if(nTracks) free(pPta);
}

//----------------------------------------------------------------------
int _defence_cap[2];
void parse_defence_cap()
{
    char feature[48];
    _defence_cap[0] = _defence_cap[1] = -1; //not supported
    if(get_device_feature("Cap-Defence", feature, sizeof(feature)) == 0) {
        if(strcmp(feature, "bundle") == 0)
            _defence_cap[0] = _defence_cap[1] = 0;
        else if(strcasecmp("no", feature)) {
            char *tok1 = NULL, *tok2 = NULL;
            if(feature[0] == '[') { //["0xNNN", "0xMMM"]
                tok1 = strtok(feature, "[\", ]");
                tok2 = strtok(NULL, "\", ]");
            }
            else { //"0xNNN:0xMMM"
                tok1 = strtok(feature, ": ,;");
                tok2 = strtok(NULL, " ");
            }
            _defence_cap[0] = strtoul(tok1, NULL, 0);
            if(tok2) _defence_cap[1] = strtoul(tok2, NULL, 0);
        }
    }
}

void get_defence_handler(p2phandle_t handle, Tcis_GetDefenceReq *req)
{
    if(_defence_cap[0] < 0) {
        TciSendCmdRespStatus(handle, TCI_CMD_GET_DEFENCE_REQ, TCI_E_UNSUPPORTED_CMD);
        return;
    }

    if(_defence_cap[0] == 0) req = NULL;
    int event = 0;
    if(_defence_cap[0] > 0)
        event = req->event;

    int slot = TCI_CMD_SET_DEFENCE_REQ | (event?((1 << event) << 16):0);

    char buff[64];
    int len = IpctLoadSetting(slot, buff, sizeof(buff));
    if(len > 0) {
        struct {
            Tcis_GetDefenceResp resp;
            DEFENCEITEM item[1];
        } setting; 
        setting.resp.nItems = 1;
        memcpy(setting.item, buff, len);
        TciSendCmdResp(handle, TCI_CMD_GET_DEFENCE_REQ, (const char*)&setting, sizeof(setting));
        return;
    }

    struct {
        Tcis_GetDefenceResp resp;
        DEFENCEITEM item[1];
    } _dflt = //默认设置, 所有功能全天使能
    {
        { 1 },
        {
            {
                { { { 0, 0, 0, 0 }, {23, 59, 59, 0 } } },
                event==0?_defence_cap[1]:(1<<event),
                0,
                0x7f
            }
        }
    };
    TciSendCmdResp(handle, TCI_CMD_GET_DEFENCE_REQ, (const char*)&_dflt, sizeof(_dflt));
}

void set_defence_handler(p2phandle_t handle, Tcis_SetDefenceReq *req)
{
    if(_defence_cap[0] < 0)
        TciSendCmdRespStatus(handle, TCI_CMD_SET_DEFENCE_REQ, TCI_E_UNSUPPORTED_CMD);

    int event = 0;

    int i;
    for(i=0; i<req->nItems; i++)
    {
        if(req->items[i].u.time_range.from.hour == 0xff)
            printf("At %s ", req->items[i].u.tr2.spec_time == TR2_S_DAY?"day":"night");
        else
            printTimeRange(&req->items[i].u.time_range);
        printf(" --- event mask: 0x%08x, day mask: 0x%02x\n", req->items[i].event_mask, req->items[i].day_mask);

        event = req->items[i].event_mask;
        if(event == ECEVENT_ALL) //不支持独立设置时传的参数
            event = 0;

        IpctSaveSetting(TCI_CMD_SET_DEFENCE_REQ | (event<<16), (const char*)&req->items[i], sizeof(req->items[i]));
    }
    TciSendCmdRespStatus(handle, TCI_CMD_SET_DEFENCE_REQ, 0);
}

void Test_set_defence()
{
    int event = 0;
    if(_defence_cap[0])
        for(event=0; event<32; event++)
            if(_defence_cap[0] & (1<<event))
                break;
    struct {
        Tcis_SetDefenceReq req;
        DEFENCEITEM item[1];
    } setting = 
    {
        { 1 },
        {
            {
                { { { 0, 0, 0, 0 }, {23, 59, 59, 0 } } },
                event?(1<<event):ECEVENT_ALL,
                0,
                0x7f
            }
        }
    };
    set_defence_handler(NULL, &setting.req);
}
void Test_get_defence()
{
    Tcis_GetDefenceReq req;
    memset(&req, 0, sizeof(req));
    if(_defence_cap[0]) {
        int i;
        for(i=0; i<32; i++) 
            if(_defence_cap[0] & (1<<i)) { req.event = i; break; }
    }
    get_defence_handler(NULL, &req);
}
//----------------------------------------------------------------------
void set_alarmtone(p2phandle_t handle, Tcis_SetAlarmTone_Req* req)
{
    printf("TCI_CMD_SET_ALARMTONE, id=%d, type=%d, af_fmt=%d, a_codec=%d\n", req->id, req->type, req->af_fmt, req->a_codec);
    if(req->id == 0)
        SA_remove("alarmton.dat"); //use default alarm-tone
    else {
        if(req->type == 1) {//url
            char *url = (char*)My_malloc(req->data_len + 1);
            memcpy(url, req->data, req->data_len);
            url[req->data_len] = '\0';
            if(http_simple_get_file(url, 8000, "alarmton.dat") != 0) {
                //failed...
            }
            My_free(url);
        }
        else if(req->type == 0) {
            SA_FILE *fp = SA_fopen("alarmton.dat", "wb");
            if(fp) {
                SA_fwrite(req->data, 1, req->data_len, fp);
                SA_fclose(fp);
            }
        }
    }
    IpctSaveSetting(TCI_CMD_SET_ALARMTONE, &req->id, sizeof(unsigned int));
    TciSendCmdRespStatus(handle, TCI_CMD_SET_ALARMTONE, 0);
}

static int _data_stage_cb(int stage, char *data, int len, void *pUser)
{
    if(stage == RDSTAGE_DATA)
    {
        //Play audio ...
        printf(".."); fflush(stdout);
    }
    return 0;
}

void set_hinttone(p2phandle_t handle, Tcis_SetHintToneReq *req)
{
    printf("TCI_CMD_SET_HINTTONE, fMask=0x%x, hint=%d, id=%d, type=%d, af_fmt=%d, a_codec=%d\n",
            (unsigned int)req->fMask, req->ht_type, req->id, req->type, req->af_fmt, req->a_codec);
    char hintfilename[24];
    sprintf(hintfilename, "hint%d.dat", req->ht_type);
    if(req->id == 0)
        SA_remove(hintfilename); //use default alarm-tone
    else {
        if(req->type == 1) {//url
            char *url = (char*)My_malloc(req->data_len + 1);
            memcpy(url, req->data, req->data_len);
            url[req->data_len] = '\0';
            printf("hinttone url: %s\n", url);

            /*边下载边播放. 实际应该在触发事件的时候播放*/
            HTTPCONN conn;
            HTTPRESP resp;
            HttpConnInit(&conn);
            int rlt = http_get_with_cb(&conn, url, NULL, 8000/*超时*/, &resp, _data_stage_cb, NULL/*pUser*/);
            if(rlt == 0) HttpCleanResponse(&resp);
            else _err("http_get_with_cb failed with: %d\n", rlt);
            HttpConnClose(&conn);

            My_free(url);
        }
        else if(req->type == 0) {
            SA_FILE *fp = SA_fopen(hintfilename, "wb");
            if(fp) {
                SA_fwrite(req->data, 1, req->data_len, fp);
                SA_fclose(fp);
            }
        }
    }
    unsigned int aa[2];
    memset(aa, 0, sizeof(aa));
    IpctLoadSetting((TCI_CMD_SET_HINTTONE<<16)|req->ht_type, aa, sizeof(aa));
    if(req->fMask & SETHINTTONE_F_SWITCH) aa[0] = req->enabled;
    if(req->fMask & SETHINTTONE_F_DATA) aa[1] = req->id;
    IpctSaveSetting((TCI_CMD_SET_HINTTONE<<16)|req->ht_type, aa, sizeof(aa));
    TciSendCmdRespStatus(handle, TCI_CMD_SET_HINTTONE, 0);
}

void print_timer_task(const Tcis_TimerTask *tt)
{
    printf("object=%d\nnum of items:%d\n", tt->object, tt->nItems);
    int i;
    const TgTimeAction *ta = tt->Items;
    for(i=0; i<tt->nItems; i++) {
        printf("   size:%d, from %02d:%02d:%02d to %02d:%20d:%02d, state:%d, repeat:0x%X, action:%d\n",
                ta->size, (int)ta->from.hour, (int)ta->from.minute, (int)ta->from.second,
                (int)ta->to.hour, (int)ta->to.minute, (int)ta->to.second,
                ta->state, ta->repeat, ta->action);
        ta++;
    }
}

