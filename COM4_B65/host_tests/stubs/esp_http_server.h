#pragma once
#include "Arduino.h"
#include <cassert>
#include <algorithm>
#include <vector>
#include <map>
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1,HTTP_GET=0,HTTP_POST=1,HTTPD_RESP_USE_STRLEN=-1;
using httpd_handle_t=void*;
struct httpd_req_t{std::string auth,status,type,body,input,custom;size_t content_len=0,readPos=0;bool noStore=false;std::map<std::string,std::string> headers;};
struct httpd_config_t{int server_port,ctrl_port,task_priority,stack_size,max_open_sockets;bool lru_purge_enable;int recv_wait_timeout,send_wait_timeout,max_uri_handlers;};
#define HTTPD_DEFAULT_CONFIG() httpd_config_t{}
struct httpd_uri_t{const char* uri;int method;esp_err_t(*handler)(httpd_req_t*);};
extern std::vector<httpd_uri_t> stubRoutes;
inline int httpd_start(httpd_handle_t* h,httpd_config_t* c){assert(c->server_port==80 && c->max_open_sockets==3);*h=reinterpret_cast<void*>(1);return ESP_OK;}
inline int httpd_stop(httpd_handle_t){stubRoutes.clear();return ESP_OK;}
inline int httpd_register_uri_handler(httpd_handle_t,const httpd_uri_t* u){stubRoutes.push_back(*u);return ESP_OK;}
inline int httpd_resp_set_status(httpd_req_t* r,const char* s){r->status=s;return ESP_OK;}
inline int httpd_resp_set_type(httpd_req_t* r,const char* s){r->type=s;return ESP_OK;}
inline int httpd_resp_set_hdr(httpd_req_t* r,const char* k,const char* v){if(!strcmp(k,"Cache-Control")&&!strcmp(v,"no-store"))r->noStore=true;return ESP_OK;}
inline int httpd_resp_send(httpd_req_t* r,const char* p,int){assert(!stubHeld);r->body=p;return ESP_OK;}
inline size_t httpd_req_get_hdr_value_len(httpd_req_t* r,const char* key){return !strcmp(key,"X-Lab-Request")?r->custom.size():r->headers[key].size();}
inline int httpd_req_get_hdr_value_str(httpd_req_t* r,const char* key,char* v,size_t n){const auto& s=!strcmp(key,"X-Lab-Request")?r->custom:r->headers[key];if(s.size()>=n)return 1;memcpy(v,s.c_str(),s.size()+1);return ESP_OK;}

inline int httpd_req_recv(httpd_req_t* r,char* p,size_t n){size_t k=std::min(n,r->input.size()-r->readPos);if(!k)return 0;memcpy(p,r->input.data()+r->readPos,k);r->readPos+=k;return int(k);}

inline int httpd_resp_send_chunk(httpd_req_t* r,const char* p,int n){if(p&&n)r->body.append(p,n);return ESP_OK;}
