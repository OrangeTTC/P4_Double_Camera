/*
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
*/
#include "platforms.h"


#include "httpclt.h"

//#include "md5.h"
void _printUsage()
{
	printf("httpclt {get url}+ \n");
	printf("httpclt {get2 url}+ \n\tcall http_get_with_cb(), save contents to ota.bin\n");
	printf("httpclt {getfile url filename}+\n");
	printf("httpclt {post url parameters}+\n");
    printf("httpclt {multi url name1=value1 name2=@filepath name3=#filepath...\n");
	//printf("httpclt put url local_file [timeout]\n");
	//printf("httpclt md5 filename\n");
}
#define printUsage() do { _printUsage(); return 1; } while(0)

int data_stage_cb(int stage, char *data, int len, void *pUser)
{
	if(stage == RDSTAGE_DATA)
	{
		write(1, data, len);
	}
	return 0;
}

#include <getopt.h>
int httpclt(int argc, char *argv[])
{
	if(argc < 3) printUsage();

    int rlt, timeout;
    HTTPRESP resp;
    HTTPCONN conn;
    char *proxy = NULL;

    timeout = 10000;

    if(proxy) HttpConnInitProxy(&conn, proxy);
	else HttpConnInit(&conn);

    int act_index = 1;
    while(act_index < argc)
    {
        if(strcmp(argv[act_index], "get") == 0)
        {
            if(act_index + 2 > argc) printUsage();
            rlt = http_get(&conn, argv[act_index+1], NULL, timeout, &resp);
            act_index += 2;
        }
        else if(strcmp(argv[act_index], "getfile") == 0)
        {
            if(act_index + 3 > argc) printUsage();
            rlt = http_get_file(&conn, argv[act_index+1], NULL, timeout, argv[act_index+2], &resp);
            act_index += 3;
        }
        else if(strcmp(argv[act_index], "post") == 0)
        {
            if(act_index + 3 > argc) printUsage();
            rlt = http_post(&conn, argv[act_index+1], NULL, argv[act_index+2], strlen(argv[act_index+2]), timeout, &resp);
            act_index += 3;
        }
        else if(strcmp(argv[act_index], "get2") == 0)
        {
            if(act_index + 2 > argc) printUsage();
            rlt = http_get_with_cb(&conn, argv[act_index+1], NULL, timeout, &resp, data_stage_cb, NULL);
            act_index += 2;
        }
        else if(strncmp(argv[act_index], "multi", 5) == 0)
        {
            const char *url = argv[2];
            int n_part = argc - 3;
            struct multi_part *parts = (struct multi_part*)My_calloc(sizeof(struct multi_part), n_part);
            for(act_index=3, n_part=0; act_index<argc; act_index++)
            {
                char *eq = strchr(argv[act_index], '=');
                if(eq)
                {
                    *eq = '\0';
                    parts[n_part].name = argv[act_index];
                    if(eq[1] == '@')
                    {
                        parts[n_part].val = eq+2; 
                        parts[n_part].type = PARTTYPE_FILE;
                        n_part ++;
                    }
                    else if(eq[1] == '#')
                    {
                        SA_FILE *fp = SA_fopen(eq+2, "rb");
                        if(fp)
                        {
                            SA_fseek(fp, 0, SEEK_END);
                            int flen = SA_ftell(fp);
                            rewind(fp);
                            char *buff = (char*)My_malloc(flen);
                            SA_fread(buff, 1, flen, fp);
                            SA_fclose(fp);

                            parts[n_part].val = buff; 
                            parts[n_part].data_len = flen;
                            parts[n_part].type = PARTTYPE_MEM;
                            parts[n_part].target = eq+2;
                            n_part ++;
                        }
                    }
                    else
                    {
                        parts[n_part].val = eq+1;
                        parts[n_part].type = PARTTYPE_VALUE;
                        n_part ++;
                    }
                }
            }
            rlt = http_post_multiparts(&conn, url, parts, n_part, 8000, &resp);
            int i;
            for(i=0; i<n_part; i++)
                if(parts[i].type == PARTTYPE_MEM)
                    My_free(parts[i].val);
            My_free(parts);
        }
        else
            break;

        if(rlt == 0)
        {
            if(resp.content)
            {
                //if(resp.status != 200) printf("%d\n", resp.status);
                //fprintf(stderr, "[%d]", resp.status);
                SA_fwrite(resp.content, 1, resp.content_length, stdout);
                printf("\n");
                HttpCleanResponse(&resp);
            }
            if(resp.status != 200)
                rlt = resp.status;
        }
    }
#if 0
	else if(strcmp(argv[1], "md5") == 0)
	{
		MD5_CTX ctx;
		char buff[4096];
		int len, i;
		unsigned char digest[16];
		SA_FILE *fp;

		if( (fp = SA_fopen(argv[2], "rb")) )
		{
			MD5Init(&ctx);
			while( (len = SA_fread(buff, 1, 4096, fp)) )
				MD5Update(&ctx, buff, len);
			MD5Final(digest, &ctx);
			for(i=0; i<16; i++) printf("%02X", digest[i]);
			printf("\n");
			SA_fclose(fp);
			return 0;
		}
		return -1;
	}
#endif
	HttpConnClose(&conn);

    HttpClientCleanup();
	return (rlt%100) + rlt/100*10;
}

int main()
{
    char *argv[] = {
        "httpclt",
        "get",
        "http://www.baidu.com"
    };

    return httpclt(3, argv);
}

