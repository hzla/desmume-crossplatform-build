// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef DESMUME_POKEMON_AUDIO_CLOCK_H
#define DESMUME_POKEMON_AUDIO_CLOCK_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace PokemonAudio {

// Discover and validate the Nitro ARM7 sound driver and its alarm queue in
// guest RAM so hacks with the same layout can use the clock adjustment.
class GuestClock
{
public:
	struct Timer {
		uint16_t tick;
		uint64_t cycles; // DeSmuME scheduler cycles (twice the ARM7 rate).
		uint16_t reload;
		bool rearm;
	};

	double Scale() const { return scale; }
	bool NeedsMaintenance(const uint8_t *ram) const;
	void Update(uint8_t *ram, Timer &timer, double target);

private:
	static constexpr uint32_t Base = 0x03800000;
	static constexpr uint32_t RamSize = 0x10000;
	static constexpr uint32_t StreamTable = 16 * 36 + 32 * 64;
	static constexpr uint64_t SynthPeriod = 0xAA8;
	static constexpr uint64_t MaxPeriod = 0x1000000;
	static constexpr unsigned MaxNodes = 64;
	struct Alarm {
		uint32_t handler = 0;
		uint32_t argument = 0;
		uint64_t nativePeriod = 0;
		uint64_t nativeDelay = 0;
		uint64_t period = 0;
		uint64_t delay = 0;
		uint64_t deadline = 0;
		double fraction = 0;
	};
	struct Queue {
		std::array<uint32_t, MaxNodes> nodes{};
		unsigned count = 0;
	};

	static bool InRam(uint32_t address, uint32_t bytes)
	{
		return address >= Base && address - Base <= RamSize - bytes && (address & 3) == 0;
	}
	static uint32_t Read32(const uint8_t *p)
	{
		return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
	}
	static uint64_t Read64(const uint8_t *p) { return Read32(p) | (uint64_t(Read32(p + 4)) << 32); }
	static void Write(uint8_t *p, uint64_t value, unsigned size)
	{
		for (unsigned i = 0; i < size; ++i)
			p[i] = uint8_t(value >> (8 * i));
	}
	static bool DriverMatches(const uint8_t *ram, uint32_t address);
	static bool WalkQueue(const uint8_t *ram, uint32_t node, Queue &queue);
	static uint32_t FindQueueRoot(const uint8_t *ram, const Queue &queue);

	uint32_t driver = 0;
	uint32_t synth = 0;
	uint32_t root = 0;
	uint64_t lastTick = 0;
	uint64_t lastCycles = 0;
	uint64_t nextProbe = 0;
	double scale = 1.0;
	std::array<Alarm, 9> alarms;
};

inline bool GuestClock::DriverMatches(const uint8_t *ram, uint32_t address)
{
	if (!InRam(address, StreamTable + 8 * 64) || address < Base + 16 * 84)
		return false;
	const uint8_t *work = ram + address - Base;
	for (unsigned i = 0; i < 16; ++i)
		if (work[i * 36 + 1] != i || (work - 16 * 84)[i * 84] != i)
			return false;
	return true;
}

inline bool GuestClock::WalkQueue(const uint8_t *ram, uint32_t node, Queue &queue)
{
	uint32_t head = node;
	for (unsigned i = 0; ; ++i)
	{
		if (i == MaxNodes || !InRam(head, 44))
			return false;
		const uint32_t prev = Read32(ram + head - Base + 20);
		if (!prev)
			break;
		if (!InRam(prev, 44) || Read32(ram + prev - Base + 24) != head)
			return false;
		head = prev;
	}

	bool found = false;
	uint32_t prev = 0;
	uint64_t lastDeadline = 0;
	for (uint32_t address = head; address; )
	{
		if (queue.count == MaxNodes || !InRam(address, 44))
			return false;
		const uint8_t *entry = ram + address - Base;
		const uint32_t handler = Read32(entry) & ~1u;
		const uint64_t deadline = Read64(entry + 12);
		if (handler < 0x037F0000 || handler >= Base + RamSize ||
		    Read32(entry + 20) != prev || deadline < lastDeadline)
			return false;
		queue.nodes[queue.count++] = address;
		found |= address == node;
		prev = address;
		lastDeadline = deadline;
		address = Read32(entry + 24);
	}
	return found;
}

inline uint32_t GuestClock::FindQueueRoot(const uint8_t *ram, const Queue &queue)
{
	uint32_t match = 0;
	for (uint32_t offset = 0; offset + 8 <= RamSize; offset += 4)
	{
		if (Read32(ram + offset) != queue.nodes[0] ||
		    Read32(ram + offset + 4) != queue.nodes[queue.count - 1])
			continue;
		const uint32_t address = Base + offset;
		const bool insideNode = std::any_of(queue.nodes.begin(), queue.nodes.begin() + queue.count,
			[address](uint32_t node) { return address + 8 > node && address < node + 44; });
		if (insideNode)
			continue;
		if (match)
			return 0;
		match = address;
	}
	return match;
}

inline bool GuestClock::NeedsMaintenance(const uint8_t *ram) const
{
	if (scale == 1.0)
		return false;
	for (unsigned i = 0; i < alarms.size(); ++i)
	{
		const Alarm &alarm = alarms[i];
		const uint8_t *work = ram + driver - Base + StreamTable + (i ? i - 1 : 0) * 64;
		if (i && work[0] == 0)
		{
			if (alarm.handler)
				return true;
			continue;
		}
		const uint8_t *node = i ? work + 20 : ram + synth - Base;
		if (Read32(node) != alarm.handler || Read32(node + 4) != alarm.argument ||
		    Read64(node + 28) != alarm.period ||
		    (i && (Read64(work + 4) != alarm.delay || Read64(work + 12) != alarm.period)))
			return true;
	}
	return false;
}

inline void GuestClock::Update(uint8_t *ram, Timer &timer, double target)
{
	target = std::isfinite(target) ? std::max(1.0, std::min(16.0, target)) : 1.0;
	if (std::abs(target - std::round(target)) < 0.0001)
		target = std::round(target);

	Queue queue;
	uint32_t soundWork = driver;
	uint32_t soundAlarm = synth;
	uint32_t queueRoot = root;
	if (!synth)
	{
		if (target == 1.0 || timer.cycles < nextProbe)
			return;
		// Retry after about half a second of emulation if the driver is not ready.
		nextProbe = timer.cycles + 33513982;
		for (uint32_t offset = 16 * 84; offset <= RamSize - StreamTable - 8 * 64; offset += 4)
		{
			if (!DriverMatches(ram, Base + offset))
				continue;
			if (soundWork)
				return;
			soundWork = Base + offset;
		}
		if (!soundWork)
			return;

		for (uint32_t offset = 0; offset + 44 <= RamSize; offset += 4)
		{
			const uint8_t *entry = ram + offset;
			if (Read64(entry + 28) != SynthPeriod || Read32(entry + 4) || Read32(entry + 8))
				continue;
			Queue candidate;
			if (!WalkQueue(ram, Base + offset, candidate))
				continue;
			const uint32_t candidateRoot = FindQueueRoot(ram, candidate);
			if (!candidateRoot)
				continue;
			if (soundAlarm)
				return;
			soundAlarm = Base + offset;
			queueRoot = candidateRoot;
			queue = candidate;
		}
		if (!soundAlarm)
			return;

		const uint64_t fire = Read64(ram + soundAlarm - Base + 12);
		uint64_t tick = (fire & ~uint64_t(0xffff)) | timer.tick;
		if (tick > fire)
		{
			if (tick < 0x10000)
				return;
			tick -= 0x10000;
		}
		if (fire - tick > SynthPeriod)
			return;
		lastCycles = timer.cycles;
		lastTick = tick;
	}
	else if (!DriverMatches(ram, driver) || !WalkQueue(ram, synth, queue) ||
	         Read32(ram + root - Base) != queue.nodes[0] ||
	         Read32(ram + root - Base + 4) != queue.nodes[queue.count - 1])
		return;

	if (timer.cycles < lastCycles)
		return;
	const uint64_t predicted = lastTick + (timer.cycles - lastCycles) / 128;
	uint64_t now = (predicted & ~uint64_t(0xffff)) | timer.tick;
	if (now + 0x8000 < predicted)
		now += 0x10000;
	else if (now > predicted + 0x8000 && now >= 0x10000)
		now -= 0x10000;
	lastCycles = timer.cycles;
	lastTick = now;

	// Do not touch guest bytes until every changed alarm has been validated.
	struct Edit { uint8_t *where; uint64_t value; };
	std::array<Edit, 9 * 5> edits;
	unsigned editCount = 0;
	auto next = alarms;
	for (unsigned i = 0; i < next.size(); ++i)
	{
		Alarm &alarm = next[i];
		uint8_t *work = ram + soundWork - Base + StreamTable + (i ? i - 1 : 0) * 64;
		uint8_t *node = i ? work + 20 : ram + soundAlarm - Base;
		if (i && work[0] == 0)
		{
			const uint8_t epoch = uint8_t(alarm.argument >> 8);
			if (alarm.handler && (work[1] == epoch || work[1] == uint8_t(epoch + 1)))
			{
				if (Read64(work + 4) == alarm.delay)
					edits[editCount++] = {work + 4, alarm.nativeDelay};
				if (Read64(work + 12) == alarm.period)
					edits[editCount++] = {work + 12, alarm.nativePeriod};
			}
			alarm = {};
			continue;
		}

		const uint32_t address = Base + uint32_t(node - ram);
		const auto end = queue.nodes.begin() + queue.count;
		const uint32_t handler = Read32(node);
		const uint32_t argument = Read32(node + 4);
		const uint64_t period = Read64(node + 28);
		const uint64_t fire = Read64(node + 12);
		const uint64_t delay = i ? Read64(work + 4) : 0;
		if (std::find(queue.nodes.begin(), end, address) == end ||
		    !period || period > MaxPeriod || delay > MaxPeriod || fire < now || fire - now > MaxPeriod ||
		    (i && (argument != ((uint32_t(work[1]) << 8) | (i - 1)) || Read64(work + 12) != period)))
			return;

		const bool fresh = handler != alarm.handler || argument != alarm.argument || period != alarm.period;
		if (fresh)
		{
			if (!i && period != SynthPeriod)
				return;
			alarm = {handler, argument, period, delay, period, delay, fire, 0.0};
		}
		else if (delay != alarm.delay)
			return;

		if (fire > alarm.deadline && (fire - alarm.deadline) % period == 0)
			alarm.fraction += ((fire - alarm.deadline) / period) * (alarm.nativePeriod * scale - period);

		const uint64_t newPeriod = std::llround(alarm.nativePeriod * target);
		const uint64_t newDelay = std::llround(alarm.nativeDelay * target);
		const bool justStarted = i && fresh && scale > 1.0 && delay &&
			fire == Read64(node + 36) && fire >= delay && fire - delay <= now;
		alarm.deadline = fire;
		if (newPeriod != period || newDelay != delay || scale != target || justStarted ||
		    std::abs(alarm.fraction) >= 0.5)
		{
			double remaining = (fire - now + alarm.fraction) * target / (fresh ? 1.0 : scale);
			// A refill alarm and PCM channel can start between maintenance passes.
			if (justStarted)
				remaining = (delay * scale - (now - (fire - delay))) * target / scale;
			const int64_t rounded = std::llround(remaining);
			if (rounded < 0)
				return;
			alarm.deadline = now + rounded;
			alarm.fraction = remaining - rounded;
			edits[editCount++] = {node + 12, alarm.deadline};
			edits[editCount++] = {node + 28, newPeriod};
			edits[editCount++] = {node + 36, alarm.deadline};
			if (i)
			{
				edits[editCount++] = {work + 4, newDelay};
				edits[editCount++] = {work + 12, newPeriod};
			}
		}
		alarm.period = newPeriod;
		alarm.delay = newDelay;
	}

	for (unsigned i = 0; i < editCount; ++i)
		Write(edits[i].where, edits[i].value, 8);
	if (editCount)
	{
		std::stable_sort(queue.nodes.begin(), queue.nodes.begin() + queue.count,
			[ram](uint32_t a, uint32_t b) { return Read64(ram + a - Base + 12) < Read64(ram + b - Base + 12); });
		for (unsigned i = 0; i < queue.count; ++i)
		{
			uint8_t *node = ram + queue.nodes[i] - Base;
			Write(node + 20, i ? queue.nodes[i - 1] : 0, 4);
			Write(node + 24, i + 1 < queue.count ? queue.nodes[i + 1] : 0, 4);
		}
		Write(ram + queueRoot - Base, queue.nodes[0], 4);
		Write(ram + queueRoot - Base + 4, queue.nodes[queue.count - 1], 4);
		const uint64_t fire = Read64(ram + queue.nodes[0] - Base + 12);
		const uint64_t delay = fire > now ? fire - now : 1;
		timer.reload = delay < 0x10000 ? uint16_t(~delay) : 0;
		timer.rearm = true;
	}
	driver = soundWork;
	synth = soundAlarm;
	root = queueRoot;
	alarms = next;
	scale = target;
	if (scale == 1.0)
		*this = {};
}

// Feed-forward from measured emulation throughput, with gentle correction
// against the output device's actual consumption.
class Pacer
{
public:
	static constexpr double ReserveSeconds = 0.060;

	double Update(double wall, double emulated, double hint, double queued)
	{
		const double dt = wall - lastWall;
		const double elapsed = emulated - lastEmulated;
		if (!initialized || dt <= 0 || dt > 0.25 || elapsed < 0 || hint != lastHint)
		{
			wallAverage = 0.030;
			emulatedAverage = hint * wallAverage;
			initialized = true;
		}
		else
		{
			const double weight = std::exp(-dt / 0.030);
			wallAverage = wallAverage * weight + dt;
			emulatedAverage = emulatedAverage * weight + elapsed;
		}
		lastWall = wall;
		lastEmulated = emulated;
		lastHint = hint;
		const double correction = std::max(0.75, std::min(1.40, 1.0 + (ReserveSeconds - queued) / 0.150));
		return std::max(1.0, std::min(16.0, emulatedAverage / wallAverage / correction));
	}

private:
	bool initialized = false;
	double lastWall = 0;
	double lastEmulated = 0;
	double lastHint = 1;
	double wallAverage = 0;
	double emulatedAverage = 0;
};

} // namespace PokemonAudio

#endif
