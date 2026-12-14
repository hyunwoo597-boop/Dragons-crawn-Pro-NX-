#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <wchar.h>
static inline wchar_t *px_win_wide(const char *s) {
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s,-1,NULL,0);
    if(!n)return NULL;
    wchar_t *p=(wchar_t*)malloc((size_t)n*sizeof(wchar_t));
    if(!p)return NULL;
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s,-1,p,n)){free(p);return NULL;}
    return p;
}
static inline FILE *px_win_fopen(const char *path,const char *mode) {
    wchar_t *p=px_win_wide(path),*m=px_win_wide(mode);
    FILE *f=p&&m?_wfopen(p,m):NULL;free(p);free(m);return f;
}
static inline int px_win_remove(const char *path) {
    wchar_t *p=px_win_wide(path);int rc=p?_wremove(p):-1;free(p);return rc;
}
static inline int px_win_rename(const char *a,const char *b) {
    wchar_t *p=px_win_wide(a),*q=px_win_wide(b);
    int rc=p&&q&&MoveFileExW(p,q,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)?0:-1;
    free(p);free(q);return rc;
}
#ifndef __cplusplus
static inline char *px_win_strndup(const char *s,size_t n) {
    size_t len=0;while(len<n&&s[len])++len;
    char *p=malloc(len+1);if(p){memcpy(p,s,len);p[len]=0;}return p;
}
#define fopen px_win_fopen
#define remove px_win_remove
#define rename px_win_rename
#define fseeko _fseeki64
#define ftello _ftelli64
#define strndup px_win_strndup
#endif
