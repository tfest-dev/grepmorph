/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "inspect.h"
#include "convert.h"
#include "cli.h"
#include "input.h"
#include "signatures.h"
#include "evidence.h"
#include "base64.h"
#include "file_search.h"
#include "grepmorph.h"
#include "morph.h"
#include "walk.h"

#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *path;
    gm_evidence *evidence;
    const gm_signature *rules;
    bool inconsistent, overflow;
    uint64_t remaining, emitted;
    gm_scan_options *options;
    bool json;
    bool output_failed;
} output_context;

static void print_usage(FILE *stream, const char *program) {
    fprintf(stream,
        "grepmorph %s\n"
        "Representation-aware binary search.\n\n"
        "Usage:\n"
        "  %s [options] [--] <query> <path> ...\n"
        "  %s --signatures DATABASE [options] [--] <path> ...\n"
        "  %s --convert [--binary|--decimal|--hex|--escaped] [--morph NAME] [--json|--raw-output] VALUE\n"
        "  %s --inspect [--offset N] [--length N] [--limit N] FILE\n"
        "  %s --help\n"
        "  %s --version\n\n"
        "--signatures scans for named byte patterns, e.g. data/signatures.gm.\n"
        "--convert shows query bytes without searching. --binary takes whole octets,\n"
        "--decimal takes space-separated bytes. --raw-output writes one morph verbatim.\n"
        "By default queries are literal bytes. Use --escaped for \\xHH, \\0, \\n, \\r, \\t, \\\\.\n"
        "--auto searches text and hex forms in the file and decoded Base64.\n"
        "--number chooses fitting integer widths or decimal float formats.\n"
        "--max-gap N permits 0..256 intervening bytes (raw, up to 128 bytes).\n"
        "--limit N stops after N results and reports an incomplete search.\n"
        "--hex accepts hexadecimal byte pairs, optionally separated by whitespace.\n"
        "--text searches validated UTF-8 text as utf8, utf16-le and utf16-be.\n"
        "--morph NAME selects a representation; repeat for a subset:\n"
        "  raw, utf8, utf16-le, utf16-be, utf32-le, utf32-be, windows-1252,\n"
        "  hex-text, hex-space, hex-colon, hex-dash, hex-escaped,\n"
        "  float32-le, float32-be, float64-le, float64-be, int8, uint8,\n"
        "  int16-le, int16-be, int32-le, int32-be, int64-le, int64-be,\n"
        "  uint16-le, uint16-be, uint32-le, uint32-be, uint64-le, uint64-be.\n"
        "hex-text encodes query bytes as contiguous hex; only A-F ignore case.\n"
        "Integers accept decimal or 0x hex. Use -- before negative queries.\n"
        "--hex and --escaped accept raw and hex storage morphs only.\n"
        "--text cannot combine with --hex or --morph.\n"
        "Text matching is exact: no case folding, normalisation or BOM required.\n"
        "--transform OP:N searches or inspects a byte view (xor, add, sub and 0..255).\n"
        "--inspect --candidates OP [--first N] previews up to --limit values (1..32).\n"
        "--decode base64 searches selected morphs inside canonical Base64 tokens.\n"
        "  Use --decode base64url for the URL alphabet and optional padding.\n"
        "  Invalid complete tokens are skipped; valid tokens are reread to search.\n"
        "--readable shows matched bytes and neighbours. --context N sets 0..256 per side.\n"
        "--json emits JSON Lines. Searches include a final completion summary.\n"
        "-- ends option parsing, allowing a query beginning with '-'.\n"
        "-r, --recursive searches directories as well as files.\n"
        "Explicit paths follow links; discovered links and special files are skipped.\n"
        "Hidden files are included; no ignore rules are applied.\n\n"
        "Output: file:0x<16-digit byte offset>:<morph>\n"
        "Exit codes: 0 = matches or successful inspection/conversion, 1 = no matches, 2 = error.\n",
        GREPMORPH_VERSION, program, program, program, program, program, program
    );
}

/* JSON is ASCII-only. Display paths map each non-ASCII byte to U+00xx;
 * path_hex is the authoritative, lossless path byte string, not a Unicode
 * normalisation. This works even for invalid UTF-8 POSIX filenames. */
static void json_string(FILE *stream, const char *text) {
    fputc('"', stream);
    for(const unsigned char *p = (const unsigned char *)text; *p != 0; ++p) {
        if(*p == '"' || *p == '\\') {
            fputc('\\', stream);
            fputc(*p, stream);
        } else if(*p < 0x20 || *p >= 0x7f) {
            fprintf(stream, "\\u%04x", (unsigned int)*p);
        } else fputc(*p, stream);
    }
    fputc('"', stream);
}

static void compact_hex(const gm_match *m) {
    for(size_t i = 0; i < m->length; ++i) printf("%02x", (unsigned)m->observed[i]);
}

static void print_json_match(output_context *output, gm_match match,
                             const gm_base64_match *decoded, const gm_signature *rule) {
    gm_transform view = output->options->transform;
    fputs("{\"schema\":\"grepmorph.results.v1\",\"type\":\"match\",\"path_display\":", stdout);
    json_string(stdout, output->path);
    fputs(",\"path_hex\":\"", stdout);
    for(const unsigned char *p = (const unsigned char *)output->path; *p != 0; ++p) {
        fprintf(stdout, "%02x", (unsigned int)*p);
    }
    fprintf(stdout, "\",\"view\":\"%s\",\"morph\":\"%s\","
            "\"source_offset\":\"0x%016" PRIx64 "\",\"source_length\":\"%" PRIu64 "\","
            "\"match_length\":\"%zu\"",
            decoded == NULL ? gm_transform_name(view) : decoded->url ? "base64url" : "base64",
            gm_morph_name(match.morph),
            decoded == NULL ? match.offset : decoded->source_offset,
            decoded == NULL ? (uint64_t)match.length : decoded->source_length,
            match.length);
    if(decoded != NULL) {
        fprintf(stdout, ",\"region_offset\":\"0x%016" PRIx64 "\","
                "\"region_length\":\"%" PRIu64 "\",\"decoded_offset\":\"0x%016" PRIx64 "\"",
                decoded->region_offset, decoded->region_length, match.offset);
    }
    if(view.op) printf(",\"value\":%u", (unsigned)view.value);
    if(rule) {
        printf(",\"signature\":\"%s\",\"category\":\"%s\",\"provenance\":",
               rule->name, rule->category);
        json_string(stdout, rule->provenance);
    }
    if(view.op || rule) {
        fputs(",\"match_hex\":\"", stdout);
        compact_hex(&match);
        putchar('"');
    }
    if(output->options->gap) printf(",\"max_gap\":%zu", output->options->gap);
    fputs("}\n", stdout);
}

static void emit_match(output_context *out, const gm_match *m, const gm_base64_match *token) {
    const gm_signature *rule = out->rules ? &out->rules[m->pattern_index] : NULL;
    /* Excluded locations consume neither a result nor the user's limit. */
    if(rule && ((rule->fixed && m->offset != rule->offset) || m->offset % rule->alignment)) return;
    if(out->emitted == UINT64_MAX) {
        out->options->stop = true;
        out->overflow = true;
        return;
    }
    ++out->emitted;
    if(out->remaining && !--out->remaining) out->options->stop = true;
    if(out->evidence) {
        out->evidence->signature = rule;
        if(!gm_show_match(out->evidence, m, token)) {
            out->inconsistent = true;
            out->options->stop = true;
        }
    } else if(out->json) {
        print_json_match(out, *m, token, rule);
    } else {
        gm_print_path(stdout, out->path);
        if(token) {
            printf(":0x%016" PRIx64 ":%s/%s:decoded=0x%016" PRIx64
                   ":region=0x%016" PRIx64 ":source-length=%" PRIu64 "\n",
                   token->source_offset, token->url ? "base64url" : "base64",
                   gm_morph_name(m->morph), m->offset, token->region_offset, token->source_length);
        } else if(rule) {
            gm_transform view = out->options->transform;
            printf(":0x%016" PRIx64 ":%s:%s", m->offset, rule->category, rule->name);
            if(view.op) printf(":%s:0x%02x", gm_transform_name(view), (unsigned)view.value);
            fputs(":bytes=", stdout);
            compact_hex(m);
            printf(":provenance=%s\n", rule->provenance);
        } else if(out->options->transform.op) {
            gm_transform view = out->options->transform;
            printf(":0x%016" PRIx64 ":%s:0x%02x/%s:span=%zu:bytes=", m->offset,
                   gm_transform_name(view), (unsigned)view.value, gm_morph_name(m->morph), m->length);
            compact_hex(m);
            putchar('\n');
        } else if(out->options->gap) {
            printf(":0x%016" PRIx64 ":raw:span=%zu\n", m->offset, m->length);
        } else printf(":0x%016" PRIx64 ":%s\n", m->offset, gm_morph_name(m->morph));
    }
    if(ferror(stdout)) {
        out->output_failed = true;
        out->options->stop = true;
    }
}

static void print_match(const gm_match *match, void *context) {
    emit_match(context, match, NULL);
}

static void print_decoded_match(const gm_base64_match *match, void *context) {
    emit_match(context, &match->decoded, match);
}

static void report_file_error(const char *path, const char *message) {
    fputs("grepmorph: ", stderr);
    gm_print_path(stderr, path);
    fprintf(stderr, ": %s\n", message);
}

static void report_open_error(const char *path, int error) {
#ifdef _MSC_VER
    char message[256];
    if(strerror_s(message, sizeof(message), error) == 0) {
        report_file_error(path, message);
    } else {
        report_file_error(path, "file open failed");
    }
#else
    report_file_error(path, strerror(error));
#endif
}

typedef struct {
    const gm_pattern *patterns;
    size_t pattern_count;
    const gm_signature *rules;
    const char *query;
    size_t radius;
    bool readable, limited;
    gm_scan_options options;
    uint64_t limit, files;
    bool automatic;
    bool decode_base64;
    gm_alphabet alphabet;
    bool json;
    uint64_t match_count;
    bool any_match;
    bool any_error;
    bool output_failed;
} search_context;

static void report_path_error(const char *path, const char *message, void *context) {
    search_context *search = context;
    report_file_error(path, message);
    search->any_error = true;
}

static bool search_file(const char *path, bool explicit_input, void *context) {
    search_context *search = context;
    FILE *stream = gm_open_regular_file_with_links(path, explicit_input);
    if(stream == NULL) {
        report_open_error(path, errno);
        search->any_error = true;
        return true;
    }
    gm_evidence evidence = {.stream = stream, .path = path, .query = search->query,
                            .radius = search->radius, .gap = search->options.gap,
                            .transform = search->options.transform};
    const bool verify = search->readable || search->decode_base64 || search->automatic;
    output_context output = {.path = path, .rules = search->rules, .json = search->json,
                             .evidence = search->readable ? &evidence : NULL, .options = &search->options,
                             .remaining = search->limit ? search->limit - search->match_count : 0};
    gm_scan_status status = GM_SCAN_OK;
    uint64_t count = 0;
    ++search->files;
    if(verify && !gm_stamp_file(stream, &evidence.before)) status = GM_SCAN_IO_ERROR;
    if(status == GM_SCAN_OK && !search->decode_base64) {
        status = gm_search_file_view(stream, search->patterns, search->pattern_count, print_match, &output,
                                     &count, &search->options);
    }
    if(status == GM_SCAN_OK && !search->options.stop && (search->decode_base64 || search->automatic)) {
        if(search->automatic && fseek(stream, 0, SEEK_SET) != 0) status = GM_SCAN_SEEK_ERROR;
        else status = gm_search_encoded(stream, search->patterns, search->pattern_count, GM_DEFAULT_CHUNK_SIZE,
                                        0, print_decoded_match, &output, &count, search->alphabet,
                                        &search->options);
    }
    if(output.overflow || output.emitted > UINT64_MAX - search->match_count) {
        report_path_error(path, "total match count exceeds uint64_t range", search);
    } else search->match_count += output.emitted;
    if(output.emitted) search->any_match = true;
    if(status != GM_SCAN_OK) report_path_error(path, gm_scan_status_name(status), search);
    if(output.inconsistent || (verify && !gm_unchanged(stream, &evidence.before)))
        report_path_error(path, "input changed or context could not be verified", search);
    if(search->limit && search->match_count >= search->limit) search->limited = true;
    if(fclose(stream) != 0) report_path_error(path, "file close failed", search);
    if(output.output_failed) {
        search->any_error = true;
        search->output_failed = true;
        return false;
    }
    return !search->options.stop;
}

static bool parse_size(const char *arg, uint64_t *value) {
    if(!*arg) return false;
    uint64_t n = 0;
    for(; *arg; ++arg) {
        if(*arg < '0' || *arg > '9') return false;
        unsigned int d = (unsigned int)(*arg - '0');
        if(n > (UINT64_MAX - d) / 10) return false;
        n = n * 10 + d;
    }
    *value = n;
    return true;
}

/* Probe the same strict conversions as explicit selections. Positive signed
 * encodings would duplicate the corresponding unsigned patterns. */
static gm_morph_status compile_preset(const uint8_t *bytes, size_t length, bool number,
                                      gm_morph_set *set, size_t *error) {
    if(!number) {
        gm_selection text = GM_SELECT_UNICODE | GM_SELECT_HEX;
        if(length == 1) text &= ~GM_RANGE(GM_MORPH_HEX_SPACE, GM_MORPH_HEX_DASH);
        gm_morph_status status = gm_morph_generate(bytes, length, text | GM_SELECT_WINDOWS, set, error);
        if(status == GM_MORPH_UNREPRESENTABLE)
            return gm_morph_generate(bytes, length, text, set, error);
        return status;
    }
    const uint8_t *digits = bytes + (bytes[0] == '-');
    bool hex = digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X');
    bool real = !hex && strpbrk((const char *)bytes, ".eE") != NULL;
    gm_selection candidates = real ? GM_SELECT_FLOAT :
                              bytes[0] == '-' ? GM_SELECT_SIGNED : GM_SELECT_UINT;
    gm_selection selection = 0;
    gm_morph_status status = GM_MORPH_INVALID_INTEGER;
    for(int m = 0; m < GM_MORPH_COUNT; ++m) {
        if(!(candidates & GM_BIT(m))) continue;
        status = gm_morph_generate(bytes, length, GM_BIT(m), set, error);
        if(status == GM_MORPH_OK) {
            selection |= GM_BIT(m);
            gm_morph_set_free(set);
        } else if(status != GM_MORPH_INTEGER_RANGE && status != GM_MORPH_INVALID_FLOAT)
            return status;
    }
    return selection ? gm_morph_generate(bytes, length, selection, set, error) : status;
}

static int run_search(search_context search, int argc, char **argv, int argument, bool recursive) {
    for(; argument < argc && !search.options.stop && !search.output_failed; ++argument) {
        const gm_walk_status status = gm_walk_path(
            argv[argument], recursive, search_file, report_path_error, &search
        );
        if(status == GM_WALK_ERROR) search.any_error = true;
    }
    if(search.readable) {
        gm_transform view = search.options.transform;
        const char *label = search.automatic ? "file and Base64 views" :
                            search.decode_base64 ? (search.alphabet == GM_URL ? "base64url" : "base64") :
                            gm_transform_name(view);
        printf("\nSearched %" PRIu64 " file(s)%s in %s", search.files,
               recursive ? " recursively" : "", label);
        if(view.op) printf(":0x%02x", (unsigned)view.value);
        else if(!search.automatic && !search.decode_base64) fputs(" view", stdout);
        fputs(" using", stdout);
        if(search.rules) printf(" %zu signature(s)", search.pattern_count);
        else {
            for(size_t i = 0; i < search.pattern_count; ++i)
                printf(" %s", gm_morph_name(search.patterns[i].morph));
        }
        printf("\n%" PRIu64 " finding(s), %s\n", search.match_count,
               search.any_error ? "incomplete (error)" : search.limited ? "limited" : "complete");
    }
    if(fflush(stdout) != 0 || ferror(stdout)) {
        fputs("grepmorph: output write failed\n", stderr);
        search.any_error = true;
    }
    if(search.limited) fputs("grepmorph: result limit reached, search incomplete\n", stderr);
    const int exit_code = search.any_error ? 2 : (search.any_match ? 0 : 1);
    if(search.json && !search.output_failed && !ferror(stdout)) {
        fprintf(stdout, "{\"schema\":\"grepmorph.results.v1\",\"type\":\"summary\","
                "%s\"matches\":\"%" PRIu64 "\",\"complete\":%s,\"exit_code\":%d}\n",
                search.limited ? "\"limited\":true," : "",
                search.match_count, (search.any_error || search.options.stop) ? "false" : "true", exit_code);
        if(fflush(stdout) != 0 || ferror(stdout)) {
            fputs("grepmorph: output write failed\n", stderr);
            search.any_error = true;
        }
    }
    return search.any_error ? 2 : exit_code;
}

int gm_cli_run(int argc, char **argv) {
    const char *program = (argc > 0 && argv != NULL && argv[0] != NULL) ?
                          argv[0] : "grepmorph";
    if(argc < 2 || argv == NULL) {
        print_usage(stderr, program);
        return 2;
    }

    if(!strcmp(argv[1], "--inspect")) return gm_inspect(argc - 2, argv + 2);
    gm_transform view = {0};
    const char *database = NULL;
    bool convert = false, raw_output = false, binary = false, decimal = false;
    bool automatic = false, number = false, gap_set = false;
    uint64_t gap = 0, limit = 0;
    bool readable = false, context_set = false;
    uint64_t radius = 16;
    bool escaped = false;
    bool hex = false;
    gm_alphabet alphabet = GM_STANDARD;
    bool decode_base64 = false;
    bool json = false;
    bool text = false;
    gm_selection selection = 0;
    bool recursive = false;
    int argument = 1;
    for(; argument < argc && argv[argument][0] == '-'; ++argument) {
        if(strcmp(argv[argument], "--") == 0) {
            ++argument;
            break;
        }
        if(strcmp(argv[argument], "--help") == 0) {
            print_usage(stdout, program);
            return fflush(stdout) == 0 ? 0 : 2;
        }
        if(strcmp(argv[argument], "--version") == 0) {
            puts(GREPMORPH_VERSION);
            return fflush(stdout) == 0 ? 0 : 2;
        }
        if(!strcmp(argv[argument], "--signatures") && !database) {
            if(++argument == argc) {
                fputs("grepmorph: --signatures requires a database path\n", stderr);
                return 2;
            }
            database = argv[argument];
            continue;
        }
        if(!strcmp(argv[argument], "--transform") && !view.op) {
            if(++argument == argc || !gm_parse_transform(argv[argument], false, &view)) {
                fputs("grepmorph: --transform requires xor:N, add:N or sub:N (0..255)\n", stderr);
                return 2;
            }
            continue;
        }
        if(!strcmp(argv[argument], "--convert") && !convert) {
            convert = true;
            continue;
        }
        if(!strcmp(argv[argument], "--raw-output") && !raw_output) {
            raw_output = true;
            continue;
        }
        if(!strcmp(argv[argument], "--binary") && !binary) {
            binary = true;
            continue;
        }
        if(!strcmp(argv[argument], "--decimal") && !decimal) {
            decimal = true;
            continue;
        }
        if(strcmp(argv[argument], "--auto") == 0 && !automatic) {
            automatic = true;
            continue;
        }
        if(strcmp(argv[argument], "--number") == 0 && !number) {
            number = true;
            continue;
        }
        if(strcmp(argv[argument], "--limit") == 0 && !limit) {
            if(++argument == argc || !parse_size(argv[argument], &limit) || !limit) {
                fputs("grepmorph: --limit requires a positive count\n", stderr);
                return 2;
            }
            continue;
        }
        if(strcmp(argv[argument], "--max-gap") == 0 && !gap_set) {
            gap_set = true;
            if(++argument == argc || !parse_size(argv[argument], &gap) || gap > GM_GAP_LIMIT) {
                fputs("grepmorph: --max-gap requires 0 to 256 intervening bytes\n", stderr);
                return 2;
            }
            continue;
        }
        if(strcmp(argv[argument], "--readable") == 0 && !readable) {
            readable = true;
            continue;
        }
        if(strcmp(argv[argument], "--context") == 0 && !context_set) {
            context_set = true;
            if(++argument == argc || !parse_size(argv[argument], &radius) || radius > 256) {
                fputs("grepmorph: --context requires 0 to 256 bytes\n", stderr);
                return 2;
            }
            continue;
        }
        if(strcmp(argv[argument], "--json") == 0 && !json) {
            json = true;
            continue;
        }
        if(strcmp(argv[argument], "--decode") == 0 && !decode_base64) {
            if(argument + 1 >= argc || (strcmp(argv[argument + 1], "base64") != 0 &&
               strcmp(argv[argument + 1], "base64url") != 0)) {
                fputs("grepmorph: --decode requires base64 or base64url\n", stderr);
                return 2;
            }
            ++argument;
            alphabet = strcmp(argv[argument], "base64url") == 0 ? GM_URL : GM_STANDARD;
            decode_base64 = true;
            continue;
        }
        if(strcmp(argv[argument], "--escaped") == 0 && !hex && !text && !escaped) {
            escaped = true;
            continue;
        }
        if(strcmp(argv[argument], "--hex") == 0 && !hex && !text && !escaped) {
            hex = true;
            continue;
        }
        if(strcmp(argv[argument], "--text") == 0 && !hex && !text && !escaped && selection == 0) {
            text = true;
            continue;
        }
        if(strcmp(argv[argument], "--morph") == 0 && !text) {
            if(argument + 1 >= argc) {
                fputs("grepmorph: --morph requires a name\n", stderr);
                return 2;
            }
            const char *name = argv[++argument];
            gm_selection bit = 0;
            for(int i = 0; i < GM_MORPH_COUNT; ++i) {
                if((GM_SELECT_ALL & GM_BIT(i)) && strcmp(name, gm_morph_name((gm_morph)i)) == 0)
                    bit = GM_BIT(i);
            }
            if(bit == 0 || (selection & bit) != 0) {
                fputs("grepmorph: unsupported or repeated morph; use --help\n", stderr);
                return 2;
            }
            selection |= bit;
            continue;
        }
        if((strcmp(argv[argument], "-r") == 0 ||
            strcmp(argv[argument], "--recursive") == 0) && !recursive) {
            recursive = true;
            continue;
        }
        fputs("grepmorph: unknown, repeated or conflicting option; use --help\n", stderr);
        return 2;
    }
    readable = readable || context_set;
    if(view.op && (convert || decode_base64 || automatic)) {
        fputs("grepmorph: choose one file view, without --auto, --decode or --convert\n", stderr);
        return 2;
    }
    if((convert && (recursive || limit || gap_set || readable || decode_base64 ||
                    (json && raw_output) || argc - argument != 1)) ||
       (!convert && (raw_output || decimal || binary)) ||
       ((binary || decimal) && ((binary && decimal) || hex || escaped || text))) {
        fputs("grepmorph: --convert takes one value and no search options or paths\n", stderr);
        return 2;
    }
    const bool byte_input = hex || escaped || binary || decimal;
    if(json && readable) {
        fputs("grepmorph: choose --json or readable context\n", stderr);
        return 2;
    }
    if((automatic || number) && ((automatic && number) || selection || text || byte_input ||
        (automatic && decode_base64))) {
        fputs("grepmorph: conflicting preset and representation options\n", stderr);
        return 2;
    }
    if(byte_input && (selection & ~(GM_SELECT_RAW | GM_SELECT_HEX)) != 0) {
        fputs("grepmorph: byte input supports only raw and hex-text storage forms\n", stderr);
        return 2;
    }
    search_context search = {.readable = readable, .radius = (size_t)radius,
        .automatic = automatic, .limit = limit, .options = {.gap = (size_t)gap, .transform = view},
        .decode_base64 = decode_base64, .alphabet = automatic ? GM_EITHER : alphabet, .json = json};
    if(database) {
        if(argument == argc || convert || gap_set || automatic || number || selection ||
           text || byte_input || decode_base64) {
            fputs("grepmorph: signature scans require paths and no query options\n", stderr);
            return 2;
        }
        size_t line;
        gm_database *db = gm_load_signatures(database, &line);
        if(!db) {
            report_file_error(database, "invalid or unreadable signature database");
            if(line) fprintf(stderr, "grepmorph: invalid signature at line %zu\n", line);
            return 2;
        }
        search.rules = db->entries;
        search.patterns = db->patterns;
        search.pattern_count = db->count;
        int result = run_search(search, argc, argv, argument, recursive);
        gm_free_signatures(db);
        return result;
    }
    if(!convert && argc - argument < 2) {
        fputs("grepmorph: provide a nonempty query and at least one path\n", stderr);
        return 2;
    }

    const char *query = argv[argument++];
    size_t needle_length = strlen(query);
    uint8_t *owned_needle = NULL;
    const uint8_t *needle = (const uint8_t *)query;
    if(escaped) {
        owned_needle = gm_parse_escaped(query, &needle_length);
        if(!owned_needle) {
            fputs("grepmorph: invalid escaped query or allocation failure\n", stderr);
            return 2;
        }
        needle = owned_needle;
    } else if(binary || decimal) {
        owned_needle = binary ? gm_parse_digits(query, &needle_length, true) :
                                 gm_parse_decimal(query, &needle_length);
        if(!owned_needle) {
            fputs("grepmorph: expected complete binary octets or decimal bytes 0..255\n", stderr);
            return 2;
        }
        needle = owned_needle;
    } else if(hex) {
        owned_needle = gm_parse_digits(query, &needle_length, false);
        if(owned_needle == NULL) {
            fputs("grepmorph: invalid hex query or allocation failure; "
                  "provide a nonempty, even number of hex digits\n", stderr);
            return 2;
        }
        needle = owned_needle;
    } else if(needle_length == 0) {
        fputs("grepmorph: empty query is not allowed\n", stderr);
        return 2;
    }

    if(text) selection = GM_SELECT_TEXT;
    if(selection == 0) selection = GM_SELECT_RAW;
    if(gap && (automatic || number || decode_base64 || selection != GM_SELECT_RAW ||
               needle_length > GM_GAP_BYTES)) {
        fputs("grepmorph: non-zero gaps require raw file bytes (up to 128)\n", stderr);
        free(owned_needle);
        return 2;
    }
    gm_morph_set morphs = {0};
    size_t error_offset = 0;
    const gm_morph_status compiled = automatic || number ?
        compile_preset(needle, needle_length, number, &morphs, &error_offset) : gm_morph_generate(
        needle, needle_length, selection, &morphs, &error_offset
    );
    free(owned_needle);
    if(compiled != GM_MORPH_OK) {
        fprintf(stderr, "grepmorph: %s", gm_morph_status_name(compiled));
        if(compiled == GM_MORPH_INVALID_UTF8 || compiled == GM_MORPH_INVALID_INTEGER ||
           compiled == GM_MORPH_INVALID_SIGNED) {
            fprintf(stderr, " at byte %zu", error_offset);
        }
        fputc('\n', stderr);
        return 2;
    }
    if(convert) {
        int status = gm_convert(&morphs, json, raw_output);
        gm_morph_set_free(&morphs);
        return status;
    }
    if((automatic || number) && !readable) {
        fputs("Selected", stderr);
        for(size_t i = 0; i < morphs.count; ++i)
            fprintf(stderr, " %s", gm_morph_name(morphs.patterns[i].morph));
        fputc('\n', stderr);
    }
    search.patterns = morphs.patterns;
    search.pattern_count = morphs.count;
    search.query = query;
    int result = run_search(search, argc, argv, argument, recursive);
    gm_morph_set_free(&morphs);
    return result;
}
