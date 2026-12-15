#include "gift_autosave.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
int main(void){
 uint8_t a[84]={0},b[84]={0};
 b[2]=4; assert(gift_cell_equal(a,b)); assert(gift_hash_cell(1,a)==gift_hash_cell(1,b));
 b[79]=2; assert(!gift_cell_equal(a,b)); assert(gift_hash_cell(1,a)!=gift_hash_cell(1,b));
 a[76]=b[76]=4; assert(gift_cell_equal(a,b)); assert(gift_hash_cell(1,a)==gift_hash_cell(1,b));
 b[76]=7; assert(!gift_cell_equal(a,b)); assert(gift_hash_cell(1,a)!=gift_hash_cell(1,b));
 b[76]=4;b[4]=1;assert(!gift_cell_equal(a,b));assert(gift_hash_cell(1,a)!=gift_hash_cell(1,b));
 size_t n=3*0xaf8d4;uint8_t *x=calloc(n,1),*y=calloc(n,1);assert(x&&y);
 x[0xa648+76]=y[0xa648+76]=7;y[0xa648+79]=2;y[0xc0+2]=99;
 assert(gift_inventory_hash(x,0)==gift_inventory_hash(y,0));
 y[0xa648+840]=1;assert(gift_inventory_hash(x,0)!=gift_inventory_hash(y,0));y[0xa648+840]=0;
 y[0xaf288]=1;assert(gift_inventory_hash(x,0)!=gift_inventory_hash(y,0));
 free(x);free(y);puts("PASS: gift inventory hash regression");
 return 0;
}
