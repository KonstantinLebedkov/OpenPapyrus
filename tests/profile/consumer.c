#include "../../include/OpenPapyrusAPI.h"
#include <assert.h>
#include <windows.h>
#include <stddef.h>
_Static_assert(sizeof(OP_API) == 48, "x64 ABI 1");
_Static_assert(sizeof(OP_Ticket) == 24, "x64 ticket");
_Static_assert(offsetof(OP_API_V2, base) == 0, "table prefix");
_Static_assert(offsetof(OP_API_V2, stack_ticket) == 72, "x64 lookup");
_Static_assert(sizeof(OP_API_V2) == 80, "x64 ABI 2");
_Static_assert(sizeof(OP_Boundary) == 64, "x64 boundary");
_Static_assert(sizeof(OP_Begin) == 96, "x64 begin");
_Static_assert(sizeof(OP_End) == 80, "x64 end");

static void finish(void* context, const OP_End* event, uint64_t cookie)
{
    (void)context;
    (void)event;
    (void)cookie;
}

int main(int argc, char** argv)
{
	assert(argc == 2);
	HMODULE module = LoadLibraryA(argv[1]);
	assert(module);
	OP_GetAPI get = (OP_GetAPI)(void*)GetProcAddress(module, "GetOpenPapyrusAPI");
	assert(get && !get(0) && !get(4));
	const OP_API* api = get(OP_ABI_V1);
	assert(api && api->size == sizeof(OP_API) && api->abi == OP_ABI_V1);
	assert((api->capabilities & OP_CAP_PROFILE) != 0);
	assert(!api->owns_vm(NULL));
	OP_Filter filter = { OP_ALL, 16, NULL, NULL };
	uint64_t token = api->subscribe(&filter);
	OP_Event event;
	uint64_t lost = 1;
	assert(token && !api->read(token, &event, 1, &lost) && !lost);
	assert(api->unsubscribe(token));
	assert(!api->unsubscribe(token));
	assert(api->read(token, &event, 1, NULL) == UINT32_MAX);
	const OP_API_V2* hooks = (const OP_API_V2*)get(2);
    assert(hooks && hooks->base.abi == OP_ABI_V2 && hooks->base.size == sizeof(*hooks));
    OP_Listener listener = { sizeof(OP_Listener), OP_TERMINAL, NULL, NULL, finish };
    uint64_t ticket = hooks->listen(&listener);
    assert(ticket && hooks->generation() && hooks->retire(ticket) == OP_DRAINED);
    const OP_API_V3* controls = (const OP_API_V3*)get(3);
    _Static_assert(offsetof(OP_API_V3, visit_bindings) == 128 && offsetof(OP_API_V3, capabilities2) == 208 && sizeof(OP_API_V3) == 216 && sizeof(OP_Site) == 128, "ABI 3 layout");
    assert(controls && controls->v2.base.abi == 3 && controls->v2.base.size == sizeof(*controls));
    assert(controls->control && !controls->control(NULL) && controls->v2.listen && controls->v2.retire == hooks->retire);
    _Static_assert(sizeof(OP_Choice) == 72 && sizeof(OP_Controller) == 32, "control structures");
    _Static_assert(sizeof(OP_ScopeBegin) == 104 && sizeof(OP_VMSnapshot) == 32, "scope structures");
    _Static_assert(sizeof(OP_ReceiverSite) == 144 && offsetof(OP_ReceiverSite, site) == 0, "receiver prefix");
    _Static_assert(sizeof(OP_Binding) == 24, "binding row");
    assert(controls->visit_bindings && (controls->v2.base.capabilities & OP_CAP_BINDINGS));
    assert(controls->v2.base.capabilities & OP_CAP_RECEIVER_ORIGIN);
    _Static_assert(offsetof(OP_API_V3, script_view) == 136 && offsetof(OP_API_V3, visit_resources) == 160, "access tail");
    _Static_assert(sizeof(OP_ScriptView) == 16 && sizeof(OP_CompletionSite) == 136, "access records");
    assert(controls->script_view && controls->visit_metadata && controls->visit_arrays && controls->visit_resources);
    assert((controls->v2.base.capabilities & OP_CAP_CHECKED_RESUME) != 0);
    _Static_assert(offsetof(OP_API_V3, visit_stacks) == 168 && offsetof(OP_API_V3, return_latent) == 176, "stack tail");
    _Static_assert(sizeof(OP_Wait) == 48 && sizeof(OP_StackView) == 80, "stack records");
    assert(controls->visit_stacks && controls->return_latent);
    _Static_assert(offsetof(OP_API_V3, begin_change) == 184 && offsetof(OP_API_V3, end_change) == 192, "admission tail");
    assert(!(controls->v2.base.capabilities & OP_CAP_SAVE_ADMISSION) && !controls->begin_change && !controls->end_change);
    _Static_assert(offsetof(OP_API_V3, can_replay_void) == 200, "checked replay tail");
    assert(!controls->can_replay_void && !(controls->v2.base.capabilities & OP_CAP_CHECKED_REPLAY));
    FreeLibrary(module);
	return 0;
}
