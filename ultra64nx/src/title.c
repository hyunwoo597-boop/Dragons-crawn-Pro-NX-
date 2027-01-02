#include "title.h"
static Service* open_service(Service* own, Result* rc) { *rc = 0; if (hosversionBefore(3, 0, 0)) return nsGetServiceSession_ApplicationManagerInterface(); *rc = nsGetApplicationManagerInterface(own); return own; }
typedef struct { NcmContentMetaKey key; u8 storage; u8 pad[7]; } Record;
Result title_push_record(u64 tid, const NcmContentMetaKey* key, NcmStorageId storage) {
    const Record r = {*key, (u8)storage, {0}}; const struct { u8 event, pad[7]; u64 tid; } in = {3 /* 설치됨 */, {0}, tid}; Result rc; Service own = {0}, *s = open_service(&own, &rc);
    if (R_SUCCEEDED(rc)) rc = serviceDispatchIn(s, 16, in, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In}, .buffers = {{&r, sizeof r}});
    serviceClose(&own); return rc;
}
void title_refresh(u64 tid) { Result rc; Service own = {0}, *s = open_service(&own, &rc); if (R_SUCCEEDED(rc)) serviceDispatchIn(s, 404, tid); serviceClose(&own); }
