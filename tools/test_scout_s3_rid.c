/* Reuse the established Remote ID corpus against the S3 C decoder port. */
#include "../espsoup/main/scout_dual/rid_decode.h"
uint8_t rust_scout_rid_wifi(const uint8_t *p,size_t n,char *id) {return (uint8_t)rid_wifi(p,n,id);}
bool rust_scout_rid_ble(const uint8_t *p,size_t n,char *id) {return rid_ble(p,n,id);}
#include "../espsoup/tests/scout/test_remote_id.c"
