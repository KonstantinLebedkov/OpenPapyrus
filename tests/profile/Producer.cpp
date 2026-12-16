#include "../../src/profile/Profiler.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace OpenPapyrus::Profile;
int main()
{
	const auto api = GetOpenPapyrusAPI(1);
	assert(api && !Enabled() && !api->subscribe(nullptr));
	SetVM(api);
	assert(api->owns_vm(api) && !api->owns_vm(nullptr));
	SetVM(nullptr);
	assert(!api->owns_vm(api));
	OP_Filter f{ OP_ALL, 32, nullptr, nullptr };
	for (auto bad : { OP_Filter{0, 1}, OP_Filter{32, 1}, OP_Filter{1, 0}, OP_Filter{1, 65537} }) {
		assert(!api->subscribe(&bad));
	}
	const auto all = api->subscribe(&f);
	OP_Filter filtered{ OP_ENTER | OP_RETURN, 1, "actor", "MOVE" };
	const auto sub = api->subscribe(&filtered);
	assert(all && sub && Enabled());
	Record(OP_ATTEMPT, 1, 1, 0, "Test", "", "Main");
	Record(OP_ENTER, 1, 1, 0, "Test", "", "Main");
	Record(OP_ENTER, 1, 2, 0, "Actor", "Ready", "Move", true);
	Record(OP_SUSPEND, 1, 2, OP_LATENT);
	std::thread([] { Record(OP_RESUME, 1, 2, OP_LATENT); Record(OP_RETURN, 1, 2); }).join();
	Record(OP_SUSPEND, 1, 1, OP_SCHEDULER);
	Record(OP_RESUME, 1, 1, OP_SCHEDULER);
	Record(OP_RETURN, 1, 1);
	OP_Event e[32]{};
	uint64_t lost = 0;
	assert(api->read(all, e, 32, &lost) == 9 && !lost);
	assert(e[0].kind == OP_ATTEMPT && !e[0].call_id && e[1].call_id);
	assert(e[2].parent_id == e[1].call_id && e[2].flags == OP_NATIVE);
	assert(e[2].thread_id != e[4].thread_id && e[2].call_id == e[5].call_id);
	assert(e[6].call_id == e[8].call_id && e[8].call_id == e[1].call_id);
	assert(!std::strcmp(e[5].state, "Ready") && e[3].reason == OP_LATENT);
	for (int i = 1; i < 9; ++i) {
		assert(e[i].sequence > e[i - 1].sequence && e[i].timestamp_ns >= e[i - 1].timestamp_ns);
	}
	assert(api->read(sub, e, 1, &lost) == 1 && lost == 1 && e[0].kind == OP_ENTER);
	assert(api->unsubscribe(sub) && !api->unsubscribe(sub));
	assert(api->read(sub, e, 1, nullptr) == UINT32_MAX);
	assert(api->read(all, nullptr, 1, nullptr) == UINT32_MAX);
	const auto gen = e[0].generation;
	Record(OP_ENTER, 2, 1, 0, std::string(190, 'a').c_str());
	Reset();
	Record(OP_ENTER, 2, 1);
	Record(OP_RETURN, 2, 1, OP_RETRY);
	Record(OP_ENTER, 2, 1);
	Record(OP_RETURN, 2, 1, OP_ABORT);
	assert(api->read(all, e, 6, &lost) == 6 && !lost);
	assert(e[0].flags == OP_TRUNCATED && e[0].script[127] == 0);
	assert(e[1].reason == OP_RESET && e[2].generation != gen && e[3].reason == OP_RETRY);
	assert(e[4].call_id != e[2].call_id && e[5].reason == OP_ABORT);
	assert(api->unsubscribe(all) && !Enabled());
	f.capacity = 32768;
	const auto stress = api->subscribe(&f);
	std::vector<std::thread> producers;
	for (uint32_t i = 1; i <= 8; ++i) {
		producers.emplace_back([i] {
			for (int j = 0; j < 2000; ++j) {
				Record(OP_ENTER, i, 1);
				Record(OP_RETURN, i, 1);
			}
		});
	}
	for (int i = 0; i < 500; ++i) {
		const auto id = api->subscribe(&filtered);
		assert(api->unsubscribe(id));
	}
	for (auto& t : producers) {
		t.join();
	}
	uint64_t last = 0;
	uint32_t count = 0;
	std::array<uint64_t, 9> ids{};
	while (auto n = api->read(stress, e, 32, &lost)) {
		assert(n <= 32 && !lost);
		for (uint32_t i = 0; i < n; ++i) {
			assert(e[i].sequence > last);
			last = e[i].sequence;
			auto& current = ids.at(e[i].stack_id);
			if (e[i].kind == OP_ENTER) {
				assert(!current);
				current = e[i].call_id;
			} else {
				assert(current && current == e[i].call_id);
				current = 0;
			}
		}
		count += n;
	}
	assert(count == 32000 && api->unsubscribe(stress) && !Enabled());
	std::puts("PASS: lifecycle, filters, loss, reset, 8 producers, 32000 events, 500 subscription cycles");
}
