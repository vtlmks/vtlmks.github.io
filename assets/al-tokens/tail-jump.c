// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT

#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#define EVENT_COUNT 6
#define CASE_COUNT 29
#define GUEST_CYCLES 96241370u
#define GUEST_INSTRUCTIONS 30646178u
#define KLAUS_PASS "Klaus passed 1 repetitions, 96241370 emulated cycles\n"

struct test_case {
	uint32_t width;
	uint32_t depth;
};

static struct test_case cases[CASE_COUNT] = {
	{ 0, 0 }, { 24, 0 }, { 28, 0 }, { 32, 0 },
	{ 24, 8 }, { 28, 8 }, { 32, 8 }, { 24, 12 }, { 28, 12 }, { 32, 12 },
	{ 24, 16 }, { 28, 16 }, { 32, 16 }, { 24, 18 }, { 24, 20 }, { 28, 20 }, { 32, 20 },
	{ 24, 22 }, { 28, 22 }, { 32, 22 }, { 24, 23 }, { 28, 24 }, { 32, 24 },
	{ 28, 26 }, { 32, 26 }, { 28, 27 }, { 32, 28 }, { 32, 30 }, { 32, 31 }
};

static char *events[EVENT_COUNT] = { "cycles:u", "instructions:u", "r1af:u", "branch-misses:u", "r1ae:u", "r100001ea0:u" };

// [=]===^=[ fail ]=============================================================================[=]
static void fail(char *message) {
	fprintf(stderr, "%s\n", message);
	exit(EXIT_FAILURE);

}

// [=]===^=[ system_failure ]====================================================================[=]
static void system_failure(char *operation) {
	perror(operation);
	exit(EXIT_FAILURE);

}

// [=]===^=[ decimal ]==========================================================================[=]
static uint64_t decimal(char *value) {
	char *end;
	errno = 0;
	uint64_t result = strtoumax(value, &end, 10);

	if(!isdigit((unsigned char)value[0]) || *end || errno) {
		fail("Invalid decimal value in command arguments or perf output");

	}
	return result;

}

// [=]===^=[ read_code ]========================================================================[=]
static uint8_t *read_code(char *name, size_t *length) {
	FILE *file = fopen(name, "rb");

	if(file) {
		struct stat info;

		if(fstat(fileno(file), &info) == 0 && info.st_size > 0) {
			*length = info.st_size;
			uint8_t *bytes = malloc(*length);

			if(bytes) {
				size_t received = fread(bytes, 1, *length, file);
				fclose(file);

				if(received == *length) {
					return bytes;

				}
				free(bytes);
				fail("Incomplete .text section");

			}
			system_failure("malloc");

		}
		fail("Unable to read .text section size");

	}
	system_failure(name);
	return NULL;

}

// [=]===^=[ text_address ]=====================================================================[=]
static uint64_t text_address(char *name) {
	FILE *file = fopen(name, "r");
	uint64_t address;

	if(!file || fscanf(file, "%" SCNx64, &address) != 1) {
		fail("Unable to read .text address");

	}
	fclose(file);
	return address;

}

// [=]===^=[ verify_layout ]====================================================================[=]
static void verify_layout(void) {
	for(uint32_t index = 4; index < CASE_COUNT; ++index) {
		struct test_case test = cases[index];
		char control[48];
		char variant[48];
		size_t control_size;
		size_t variant_size;
		snprintf(control, sizeof(control), "tail-%u-0.text", test.width);
		snprintf(variant, sizeof(variant), "tail-%u-%u.text", test.width, test.depth);
		uint8_t *independent = read_code(control, &control_size);
		uint8_t *dependent = read_code(variant, &variant_size);
		snprintf(control, sizeof(control), "tail-%u-0.vma", test.width);
		snprintf(variant, sizeof(variant), "tail-%u-%u.vma", test.width, test.depth);

		if(control_size != variant_size || text_address(control) != text_address(variant)) {
			fail("Variant changed .text size or address");

		}

		size_t changes = 0;

		for(size_t offset = 0; offset < control_size; ++offset) {
			if(independent[offset] != dependent[offset]) {
				if(offset < 2 || offset + 1 >= control_size || memcmp(independent + offset - 2, "\x45\x8d\x5a\x01", 4) || memcmp(dependent + offset - 2, "\x45\x8d\x5b\x01", 4)) {
					fail("Variant changes bytes outside the LEA source register");

				}
				++changes;

			}
		}

		if(changes != 222u * test.depth) {
			fprintf(stderr, "%u LEAs at depth %u: %zu source changes, expected %u\n", test.width, test.depth, changes, 222u * test.depth);
			exit(EXIT_FAILURE);

		}
		free(dependent);
		free(independent);

	}
}

// [=]===^=[ start_command ]====================================================================[=]
static FILE *start_command(char **command, pid_t *pid) {
	int channel[2];

	if(pipe(channel) != 0) {
		system_failure("pipe");

	}

	*pid = fork();

	if(*pid < 0) {
		system_failure("fork");

	} else if(*pid == 0) {
		close(channel[0]);

		if(dup2(channel[1], STDOUT_FILENO) < 0 || dup2(channel[1], STDERR_FILENO) < 0) {
			_exit(126);

		}
		close(channel[1]);
		execvp(command[0], command);
		perror(command[0]);
		_exit(127);

	}
	close(channel[1]);
	FILE *output = fdopen(channel[0], "r");

	if(!output) {
		system_failure("fdopen");

	}
	return output;

}

// [=]===^=[ finish_command ]===================================================================[=]
static void finish_command(FILE *output, pid_t pid) {
	int status;

	if(ferror(output)) {
		system_failure("reading command output");

	}
	fclose(output);

	if(waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		fail("The Klaus or perf command failed");

	}
}

// [=]===^=[ verify_workload ]==================================================================[=]
static void verify_workload(char *image, char *cpu) {
	char *command[] = { "timeout", "10s", "taskset", "-c", cpu, "./diagnostic", image, "1", "0x3469", NULL };
	pid_t pid;
	FILE *output = start_command(command, &pid);
	char *line = NULL;
	size_t capacity = 0;
	uint64_t instructions = 0;
	uint32_t passed = 0;

	while(getline(&line, &capacity, output) >= 0) {
		uint64_t count;

		if(!strcmp(line, KLAUS_PASS)) {
			passed = 1;

		} else if(sscanf(line, "opcode %*x %" SCNu64, &count) == 1) {
			instructions += count;

		} else {
			fputs(line, stderr);

		}
	}
	free(line);
	finish_command(output, pid);

	if(!passed || instructions != GUEST_INSTRUCTIONS) {
		fail("Klaus cycles or guest instruction count differs from the study");

	}
}

// [=]===^=[ measure_case ]=====================================================================[=]
static void measure_case(struct test_case test, char *image, char *cpu, char *group, uint64_t *counts) {
	char binary[48];
	snprintf(binary, sizeof(binary), "./tail-%u-%u", test.width, test.depth);
	char *command[] = { "timeout", "10s", "perf", "stat", "--no-scale", "-x", ";", "-e", group, "--", "taskset", "-c", cpu, binary, image, "1", "0x3469", NULL };
	pid_t pid;
	FILE *output = start_command(command, &pid);
	char *line = NULL;
	size_t capacity = 0;
	uint32_t found = 0;
	uint32_t passed = 0;

	while(getline(&line, &capacity, output) >= 0) {
		if(!strcmp(line, KLAUS_PASS)) {
			passed = 1;
			continue;

		}
		char *rest = line;
		char *count = strsep(&rest, ";");
		strsep(&rest, ";");
		char *event = strsep(&rest, ";");
		char *running = strsep(&rest, ";");
		char *coverage = strsep(&rest, ";\n");

		for(uint32_t index = 0; event && index < EVENT_COUNT; ++index) {
			if(!strcmp(event, events[index])) {
				char *end;

				if(!running || !coverage || !decimal(running) || strtod(coverage, &end) != 100.0 || *end || (found & (1u << index))) {
					fprintf(stderr, "%s: incomplete or duplicate counter %s\n", binary, event);
					exit(EXIT_FAILURE);

				}
				counts[index] = decimal(count);
				found |= 1u << index;
				break;

			}
		}
	}
	free(line);
	finish_command(output, pid);

	if(!passed || found != (1u << EVENT_COUNT) - 1) {
		fprintf(stderr, "%s: Klaus or counter check failed\n", binary);
		exit(EXIT_FAILURE);

	}
}

// [=]===^=[ json_string ]======================================================================[=]
static void json_string(char *value) {
	putchar('"');

	for(; *value; ++value) {
		uint8_t byte = *value;

		if(byte == '"' || byte == '\\') {
			putchar('\\');
			putchar(byte);

		} else if(byte < 0x20) {
			printf("\\u%04x", byte);

		} else {
			putchar(byte);

		}
	}
	putchar('"');

}

// [=]===^=[ metadata_file ]====================================================================[=]
static void metadata_file(char *key, char *path, char *prefix) {
	printf(",\"%s\":", key);
	FILE *file = fopen(path, "r");
	char *line = NULL;
	size_t capacity = 0;
	char *value = "unavailable";

	if(file) {
		while(getline(&line, &capacity, file) >= 0) {
			if(!prefix || !strncmp(line, prefix, strlen(prefix))) {
				value = prefix ? strchr(line, ':') + 1 : line;
				value += strspn(value, " \t");
				value[strcspn(value, "\r\n")] = '\0';
				break;

			}
		}
		fclose(file);

	}
	json_string(value);
	free(line);

}

// [=]===^=[ write_metadata ]===================================================================[=]
static void write_metadata(uint32_t cpu, uint32_t controller, uint32_t rounds, char *image_hash, char *compiler) {
	struct utsname host;

	if(uname(&host) != 0) {
		system_failure("uname");

	}
	printf("{\"metadata\":{\"cpu\":%u,\"controller\":%u,\"rounds\":%u,\"guest_instructions\":%u,\"guest_cycles\":%u,\"scheduling\":\"SCHED_OTHER\",\"coverage_percent\":100,\"kernel\":", cpu, controller, rounds, GUEST_INSTRUCTIONS, GUEST_CYCLES);
	json_string(host.release);
	fputs(",\"compiler\":", stdout);
	json_string(compiler);
	metadata_file("model", "/proc/cpuinfo", "model name");
	metadata_file("microcode", "/proc/cpuinfo", "microcode");
	metadata_file("boost", "/sys/devices/system/cpu/cpufreq/boost", NULL);
	char path[256];
	snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpufreq/scaling_governor", cpu);
	metadata_file("governor", path, NULL);
	snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/topology/thread_siblings_list", cpu);
	metadata_file("siblings", path, NULL);
	metadata_file("perf", "perf-version", NULL);
	fputs(",\"image_sha256\":", stdout);
	json_string(image_hash);
	fputs(",\"source_sha256\":{", stdout);
	FILE *sources = fopen("source.sha256", "r");

	if(!sources) {
		system_failure("source.sha256");

	}
	char digest[65];
	char name[256];
	char *separator = "";

	while(fscanf(sources, "%64s %255s", digest, name) == 2) {
		fputs(separator, stdout);
		json_string(name);
		putchar(':');
		json_string(digest);
		separator = ",";

	}
	fclose(sources);
	fputs("}},\"samples\":[\n", stdout);

}

// [=]===^=[ main ]=============================================================================[=]
int main(int argc, char **argv) {
	if(argc == 2 && !strcmp(argv[1], "--cases")) {
		for(uint32_t index = 0; index < CASE_COUNT; ++index) {
			printf("%u %u\n", cases[index].width, cases[index].depth);

		}
		return EXIT_SUCCESS;

	}

	if(argc < 4 || ((argc - 4) & 1)) {
		fail("Expected ROM, image hash, compiler version, and optional CPU, controller, or round arguments");

	}
	uint32_t cpu = 9;
	uint32_t controller = 11;
	uint32_t rounds = 7;

	for(int index = 4; index < argc; index += 2) {
		uint64_t value = decimal(argv[index + 1]);

		if(!strcmp(argv[index], "--cpu") && value < CPU_SETSIZE) {
			cpu = value;

		} else if(!strcmp(argv[index], "--controller") && value < CPU_SETSIZE) {
			controller = value;

		} else if(!strcmp(argv[index], "--rounds") && value && value <= UINT32_MAX) {
			rounds = value;

		} else {
			fail("Invalid CPU, controller, or round argument");

		}
	}

	if(cpu == controller) {
		fail("The CPU and controller must be distinct");

	}
	struct sched_param policy = { 0 };
	cpu_set_t affinity;
	CPU_ZERO(&affinity);
	CPU_SET(controller, &affinity);

	if(sched_setscheduler(0, SCHED_OTHER, &policy) != 0 || sched_setaffinity(0, sizeof(affinity), &affinity) != 0) {
		system_failure("setting scheduling or CPU affinity");

	}
	char cpu_argument[16];
	snprintf(cpu_argument, sizeof(cpu_argument), "%u", cpu);
	verify_layout();
	verify_workload(argv[1], cpu_argument);
	write_metadata(cpu, controller, rounds, argv[2], argv[3]);
	char group[128];
	snprintf(group, sizeof(group), "{%s,%s,%s,%s,%s,%s}:D", events[0], events[1], events[2], events[3], events[4], events[5]);

	for(uint32_t round = 0; round < rounds; ++round) {
		for(uint32_t index = 0; index < CASE_COUNT; ++index) {
			struct test_case test = cases[(round & 1) ? CASE_COUNT - 1 - index : index];
			uint64_t counts[EVENT_COUNT];
			measure_case(test, argv[1], cpu_argument, group, counts);
			printf("%s{\"round\":%u,\"width\":%u,\"depth\":%u,\"counts\":{", round || index ? ",\n" : "", round + 1, test.width, test.depth);

			for(uint32_t event = 0; event < EVENT_COUNT; ++event) {
				printf("%s\"%s\":%" PRIu64, event ? "," : "", events[event], counts[event]);

			}
			fputs("}}", stdout);

		}
	}
	puts("\n]}");

	if(fflush(stdout) == EOF) {
		system_failure("writing sweep output");

	}
	return EXIT_SUCCESS;

}
