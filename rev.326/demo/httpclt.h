#ifndef __httpclt_h__
#define __httpclt_h__

#include "platforms.h"

//----------------------------------
#define __ssl_impl_MBEDTLS__ 1
#define __ssl_impl_OPENSSL__ 2
#ifndef CONFIG_SSL_SUPPORT
#define CONFIG_SSL_SUPPORT __ssl_impl_MBEDTLS__
#endif
//----------------------------------

#define SAVE_HOST

#ifdef __cplusplus
extern "C" {
#endif
//-----------------------------------------------
#define PROTOCOL_HTTP  0
#define PROTOCOL_HTTPS 1
#define PROTOCOL_WS    2
#define PROTOCOL_WSS   3
#define IS_SECURITY(p) ((p)==PROTOCOL_HTTPS||(p)==PROTOCOL_WSS)
//https.h
typedef struct _tagTcpConn {
    SA_SOCKET sock;
#if CONFIG_SSL_SUPPORT != 0
    void *ssl_session;
#endif
} TCPCONN;

typedef struct _tagHttpConn {
	TCPCONN tconn;
    //int protocol; //PROTOCOL_xxx
    SA_BOOL bProxied;
#ifdef SAVE_HOST
    char host[96];
	int port;
#endif
} HTTPCONN;

#define CONN_E_TIMEOUT	-2
#define CONN_E_SOCKET	-3
#define CONN_E_PEER_CLOSED -4
#define CONN_E_RESOLVE	-5
#define CONN_E_CONNECT	-6
#define CONN_E_SSL	-7
#define CONN_E_GENERIC	-8
#define CONN_E_WS_HANDSHAKE -9
#define CONN_E_INVALID_HANDLE -10
#define CONN_E_SERVER_DOWN -11
#define CONN_E_INVALID_PROTOCOL -12

const char *http_errstr(int err);
typedef int (*my_resolver_func)(const char *host, unsigned int *ips, int size, int *port);
extern my_resolver_func _my_resolver;

int normal_resolver(const char *host, unsigned int *ips, int size, int *port);

const char *HttpCltGetErrorString(int err);

int http_parse_url(const char *url, int *protocol, char *user, char *pswd, char *host/*host[64]*/, int *port, const char **path);

//nbo_ip, nbo_port: IP and Port in network-byte-order
//return: index in nbo_ip which is connected to
int TcpConnectMIp(const unsigned int *nbo_ip, int n_ip, unsigned short nbo_port, int timeout, /*OUT*/SA_SOCKET *_sock);

int TcpConnectM(const char **ips, int n_ip, int port, int timeout, /*OUT*/SA_SOCKET *_sock);

//return: 0: ok; none-zeor: error code
int TcpConnect(const char *host, int port, int timeout, /*OUT*/SA_SOCKET *_sock);

//connect to all ips Simultaneously
int TcpConnectS(const char *host, int port, int timeout, SA_SOCKET *_sock);

typedef int (*TCPCONNECTOR)(const char *host, int port, int timeout, SA_SOCKET *_sock);
//c: TcpConnect or TcpConnectS
//Influence all connecting requests
//void http_set_connector(TCPCONNECTOR c);

//c: 0: default (TcpConnect)
//   1: TcpConnectS
//   2: TcpConnectS with double addresses
void http_set_connector(int c);

int TcpConnConnect(int ssl, const char *host, int port, int timeout, /*OUT*/TCPCONN *tconn);

/** read, return: >0  num of bytes read,
                   0  peer closed
                  <0  error code
*/
int TcpConnWaitRead(TCPCONN *conn, void *buff, int size, int wait_ms/*<0: don't wait*/);
/** loop until all bytes are sent, or error occurs */
int TcpConnWaitWriteN(TCPCONN *conn, const char *buff, int size, int wait_ms/*<0: don't wait*/);
void TcpConnClose(TCPCONN *conn);

void HttpConnInit(HTTPCONN *conn);
void HttpConnInitProxy(HTTPCONN *conn, const char *proxy/*http proxy*/);
int HttpConnOpen(const char *url, HTTPCONN *conn, int timeout);
int HttpConnAttach(HTTPCONN *conn, int protocol, int sock);
void HttpConnClose(HTTPCONN *conn);

typedef enum { 
    HTTP_METHOD_GET, 
    HTTP_METHOD_PUT, 
    HTTP_METHOD_POST, 
    HTTP_METHOD_DELETE, 
    HTTP_METHOD_HEAD, 
    HTTP_METHOD_CONNECT, 
    HTTP_METHOD_OPTIONS, 
    HTTP_METHOD_MAX 
} HTTPMETHOD;
const char *http_method_name(HTTPMETHOD method);

typedef enum {
    TRANSFER_ENCODING_CHUNKED = 1
} TRANSFERENCODING;
typedef enum {
    CONTENT_TYPE_URLENCODED_FORMDATA = 1,
    CONTENT_TYPE_MULTIPART_FORMDATA = 2
} CONTENTTYPE;

struct HttpRequestOptions;
typedef struct HttpRequestOptions HTTPREQOPTIONS;
typedef int (*SENDBODYCALLBACK)(HTTPCONN *conn, const HTTPREQOPTIONS *options, void *pUser, int timeout);
//A way to change headers. e.x.: Host: 117.24.111.222 ==> Host: hub.plt.tange365.com
typedef int (*HEADERCALLBACK)(const char *header, char *value, int size, void *pUser); 
struct HttpRequestOptions {
    //int              content_length;
    TRANSFERENCODING transfer_encoding;
    CONTENTTYPE      content_type;
    char             *multipart_boundary;
    const char       *user, *password; //basic realm

    const char       *extra_headers;

    //--------hidden---------------------
    SENDBODYCALLBACK sendbody_cb; //return: number of bytes sent(>0) or error code(<0)
    HEADERCALLBACK   header_cb;
    void             *pUser;
};

//return: >0: number of bytes sent
//        <0: error code
int HttpSimpleRequest(HTTPCONN *conn, HTTPMETHOD method, const char *url, const HTTPREQOPTIONS *options, 
    const char *body, unsigned int body_len, int timeout);

int HttpConnSend(HTTPCONN *conn, const char *buff, int size, int wait_ms);
int HttpConnSendChunk(HTTPCONN *conn, const char *chunk, int chunk_len, int timeout);
#define HttpConnSendZeroChunk(conn, timeout) HttpConnSendChunk(conn, NULL, 0, timeout)
int HttpConnWaitRead(HTTPCONN *conn, void *buff, int size, int wait_ms);

#define RDSTAGE_STATUS		0
#define RDSTAGE_CONTENT_LENGTH	1
#define RDSTAGE_DATA		2
#define RDSTAGE_FINISHED	3
#define RDSTAGE_HEADER		4

typedef int (* HTTPRESPSTAGECB)(int stage, char *pData, int len, void *pUserData);

typedef struct _tagHttpResp {
    //---------统计信息---------
    int byt_sent;   //http_put_file 文件长度
    //--------------------------
	int status;
	char *location;
	char *content;
	int content_length;
    char *filename; //Content-Disposition: attachment; filename="..."

    //data out of response(ex. websocket data send from server)
    char *extra_data;
    int  extra_len;

    //------------------------
    unsigned int rx, tx;
} HTTPRESP;

#define EHTTP_HEADER    -101
#define EHTTP_URL       -102
#define EHTTP_CREATE_FILE	-103
#define EHTTP_OPEN_FILE -104

int HttpRecvResponseWithCB(TCPCONN *conn, HTTPRESP *resp, HTTPRESPSTAGECB cb, void *pUser, int timeout/*ms*/);
/* Return: 0 - ok
	  <0 - error code defined before
	  other - return value from callback. for clarification, callback function should return a positive value to indicate an error condition
*/

/*if header is NULL, (int)value is status value */
typedef int (* HTTPHEADERCB)(const char *header, const char *value, void *pUserData);
/* if cb_stage is not NULL, content is handle in cb_stage. when returned, resp->content is NULL */
int HttpRecvResponseEx(HTTPCONN *conn, HTTPRESP *resp, int timeout, HTTPRESPSTAGECB cb_stage, HTTPHEADERCB cb_header, void *pUserData);
int HttpRecvResponse(HTTPCONN *conn, HTTPRESP *resp, int timeout);

int HttpRecvFile(HTTPCONN *conn, const char *local, int timeout, HTTPRESP *resp);
void HttpCleanResponse(HTTPRESP *resp);

void HttpClientCleanup(void);

int http_get(HTTPCONN *conn, const char *url, HTTPREQOPTIONS *options, int timeout, HTTPRESP *resp);
int http_get_file(HTTPCONN *conn, const char *url, HTTPREQOPTIONS *options, int timeout, const char *fname, HTTPRESP *resp);    
int http_post(HTTPCONN *conn, const char *url, HTTPREQOPTIONS *options, const char *body, 
    unsigned int body_len, int timeout, HTTPRESP *resp);

int http_get_with_cb(HTTPCONN *conn, const char *url, HTTPREQOPTIONS *options, int timeout, 
    HTTPRESP *resp, HTTPRESPSTAGECB cb_stage, void *pUser);
int http_post_with_cb(HTTPCONN *conn, const char *url, HTTPREQOPTIONS *options, 
        const char *body, unsigned int body_len, int timeout, 
        HTTPRESP *resp, HTTPRESPSTAGECB cb_stage, void *pUser);

int http_put(HTTPCONN *conn, const char *url, HTTPREQOPTIONS *options, const char *body, 
    unsigned int body_len, int timeout, HTTPRESP *resp);
int http_put_file(HTTPCONN *conn, const char *url, HTTPREQOPTIONS *options, const char *file, int timeout, HTTPRESP *resp);

struct FileSeg {
    SA_FILE *fp;
    int offset, length;
};
int http_put_file_seg(HTTPCONN *conn, const char *url, HTTPREQOPTIONS *options, struct FileSeg *fseg, int timeout, HTTPRESP *resp);

#define PARTTYPE_VALUE  0
#define PARTTYPE_FILE   1
#define PARTTYPE_MEM    2
struct multi_part {
    int type;
    char *name;

    //val is:
    //  - local file name if type is   _FILE
    //  - value of name if type is     _VALUE
    //  - pointer to buffer if type is _MEM
    char *val;

    //when type is _FILE or _MEM
    char *content_type;
    char *target;  //target file name

    //when type is _MEM
    //data length pointed by val
    int  data_len; 
};
/** post with multipart/form-data */
int http_post_multiparts(HTTPCONN *conn, const char *url, const struct multi_part *parts,  int n_part, int timeout, HTTPRESP *resp);

int http_simple_get(const char *url, int timeout, HTTPRESP *resp);
int http_simple_get_file(const char *url, int timeout, const char *fname);
int http_simple_put_file(const char *url, const char *path, int timeout);

//for requests with no body, like HEAD/DELETE/OPTIONS/...
int http_do(HTTPCONN *conn, HTTPMETHOD method, const char *url, HTTPREQOPTIONS *options, int timeout, HTTPRESP *resp);
int http_simple_do(HTTPMETHOD method, const char *url, int timeout, HTTPRESP *resp);

#include <time.h>

int http_util_time2inetp_r(time_t time, char *in_tm);
char *http_util_time2inetp(unsigned int time);
//return: 1-ok; 0-fault date time format
int http_util_inetp2tm(char *in_tm, struct tm *tm);

char *http_util_urlencode(const char *s, char *t, int size);

int http_util_hex2bin(const char *hex, int len, unsigned char *bin, int size);
char* http_util_bin2hex(const unsigned char *bin, int len, char *hex, int is_capital);

#ifdef __cplusplus
}
#endif

#endif

