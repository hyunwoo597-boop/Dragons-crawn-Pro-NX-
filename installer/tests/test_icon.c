#include "../source/icon.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c, char **v) { FILE *f = fopen(v[1], "rb"); fseek(f, 0, 2); long n = ftell(f); rewind(f); unsigned char *b = malloc(n); fread(b, 1, n, f); fclose(f);
  size_t on; unsigned char *j = px_icon_jpeg(NULL, 0, b, n, &on); if (!j) return 1; f = fopen(v[2], "wb"); fwrite(j, 1, on, f); fclose(f); printf("%zu\n", on); return 0; }
