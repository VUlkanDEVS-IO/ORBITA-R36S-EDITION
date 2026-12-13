#include "catalog/catalog.h"
#include <stdio.h>
int main(void){
 if(oc_init()<0)return 1;
 int n=oc_count();
 if(n<0||oc_search_count("")!=n||oc_count_favorites()<0||oc_count_recent()<0)return 2;
 oc_game_t g;
 if(n>0&&!oc_get(0,&g))return 3;
 if(oc_search_count("this-title-should-not-exist-xyz")!=0)return 4;
 oc_shutdown();
 puts("catalog cache/search smoke: OK");
 return 0;
}
