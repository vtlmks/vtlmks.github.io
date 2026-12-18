// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#include <sys/resource.h>

struct point {
	uint64_t start;
	uint64_t end;
	uint64_t switches;
	double aligned;
	double shifted;
};

// [=]===^=[ context_switches ]==================================================================[=]
static uint64_t context_switches(void) {
	struct rusage usage;

	if(getrusage(RUSAGE_THREAD, &usage)) {
		perror("getrusage");
		exit(EXIT_FAILURE);

	}

	return usage.ru_nvcsw + usage.ru_nivcsw;

}

// [=]===^=[ sample_pair ]=======================================================================[=]
static struct point sample_pair(void) {
	struct point point;

	point.start = timestamp();
	point.aligned = measure(0);
	point.shifted = measure(128);
	point.end = timestamp();
	point.switches = context_switches();
	return point;

}

// [=]===^=[ timeline ]==========================================================================[=]
static void timeline(struct point *points, size_t capacity, uint64_t window, uint32_t step) {
	char *mode = step == PASSES ? "continuous" : "sampled";
	size_t count = 0;
	size_t streak = 0;
	size_t events = 0;
	double longest = 0;
	size_t first = 0;

	pause_trial();
	measure(128);
	uint64_t initial = context_switches();
	points[count++] = sample_pair();
	uint64_t start = timestamp();

	for(uint32_t pass = 1; pass <= PASSES; ++pass) {
		train(pass - 1);

		if(pass < PASSES && pass % step == 0) {
			points[count++] = sample_pair();

		}
	}

	uint64_t stop = timestamp();
	size_t hold = count;

	do {
		if(count == capacity - 1) {
			fputs("Observation buffer exhausted\n", stderr);
			exit(EXIT_FAILURE);

		}

		points[count++] = sample_pair();

	} while(points[count - 1].end - stop < window);

	pause_trial();
	measure(128);
	points[count] = sample_pair();
	double baseline = points[0].aligned / points[0].shifted;

	for(size_t i = 0; i <= count; ++i) {
		struct point *p = points + i;
		char *phase = !i ? "before" : i < hold ? "training" : i == count ? "reset" : "hold";
		uint32_t passes = i < hold ? i * step : PASSES;
		uint64_t switches = p->switches - (i ? points[i - 1].switches : initial);
		double ratio = (p->aligned / p->shifted) / baseline;
		double elapsed = ((int64_t)p->start - (int64_t)start) / 1e6;
		double since_stop = ((int64_t)p->start - (int64_t)stop) / 1e6;

		if(i < count && ratio >= 1.10) {
			++streak;

			if(streak == 2) {
				++events;

				if(events == 1) {
					first = i - 1;

				}
			}
		} else {
			if(streak >= 2) {
				double span = (points[i - 1].end - points[i - streak].start) / 1e6;

				if(span > longest) {
					longest = span;

				}

				fprintf(stderr, "%s: %.3f to %.3f ms, %.3f ms observed, %zu pairs, %s\n", mode, (points[i - streak].start - start) / 1e6, (points[i - 1].end - start) / 1e6, span, streak, i == count ? "still slow at cutoff" : "below threshold at next probe");

			}

			streak = 0;

		}

		printf("%s,%s,%u,%.6f,%.6f,%.6f,%.4f,%.4f,%.4f,%ju,%zu\n", mode, phase, passes, elapsed, since_stop, (p->end - p->start) / 1e6, p->aligned, p->shifted, 100 * (ratio - 1), (uintmax_t)switches, streak);

	}

	fprintf(stderr, "%s: training ended at %.3f ms, episodes %zu", mode, (stop - start) / 1e6, events);

	if(events) {
		fprintf(stderr, ", first slow pair at %.3f ms after %u " TRAINER_LABEL " calls, longest observed %.3f ms", (points[first].start - start) / 1e6, first < hold ? (uint32_t)first * step : PASSES, longest);

	}

	fprintf(stderr, ", switches before sleep %ju, after sleep %+.1f%%\n", (uintmax_t)(points[count - 1].switches - initial), 100 * ((points[count].aligned / points[count].shifted) / baseline - 1));

}
