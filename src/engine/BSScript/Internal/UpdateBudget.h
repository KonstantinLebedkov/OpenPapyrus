#pragma once

#include <array>
#include <chrono>

namespace Engine::BSScript::Internal
{
	// DIVERGENCE: Adapt only the three work queues. A cleanup sweep can use its
	// entire slice scanning live entries even when there is nothing to reclaim.
	class UpdateBudget
	{
	public:
		enum Queue : unsigned
		{
			Reset,
			Resume,
			Message,
			Count
		};

		struct Sample
		{
			std::chrono::duration<float, std::milli> elapsed;
			bool                                     pending;
		};

		[[nodiscard]] float Share(Queue a_queue) const
		{
			return static_cast<float>(units[a_queue]) / kTotal;
		}

		void Advance(float a_budgetMS, const std::array<Sample, Count>& a_samples)
		{
			if (a_budgetMS <= 0.0f) {
				return;
			}

			const float step = a_budgetMS / kTotal;
			bool        quiet = true;
			for (unsigned i = 0; i < Count; ++i) {
				if (a_samples[i].pending || a_samples[i].elapsed.count() >= step * units[i]) {
					quiet = false;
				}
			}

			if (quiet) {
				for (unsigned i = 0; i < Count; ++i) {
					if (units[i] > kDefault[i]) {
						for (unsigned j = 0; j < Count; ++j) {
							if (units[j] < kDefault[j]) {
								--units[i];
								++units[j];
								break;
							}
						}
					}
				}
				return;
			}

			// Each backlogged queue may borrow one whole unused step. Rotate the
			// first recipient when there is only enough slack for one queue.
			const unsigned start = first;
			for (unsigned n = 0; n < Count; ++n) {
				const auto to = (start + n) % Count;
				if (!a_samples[to].pending) {
					continue;
				}

				unsigned from = Count;
				for (unsigned i = 0; i < Count; ++i) {
					const auto& sample = a_samples[i];
					if (sample.pending || units[i] <= kFloor || sample.elapsed.count() > (units[i] - 1) * step) {
						continue;
					}
					if (from == Count || sample.elapsed * units[from] < a_samples[from].elapsed * units[i]) {
						from = i;
					}
				}
				if (from == Count) {
					break;
				}
				--units[from];
				++units[to];
				first = (to + 1) % Count;
			}
		}

	private:
		// One unit is 0.25 percentage points. The two cleanup passes keep 5% each.
		static constexpr unsigned                    kTotal = 400;
		static constexpr unsigned                    kFloor = 20;
		static constexpr std::array<unsigned, Count> kDefault{ 20, 60, 280 };
		std::array<unsigned, Count>                  units = kDefault;
		unsigned                                     first = 0;
	};
}
