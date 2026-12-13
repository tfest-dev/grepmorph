#include "evidence.h"
#include "test_check.h"

int main(int argc, char **argv) {
    CHECK(argc == 2);
    FILE *stream = NULL;
#ifdef _MSC_VER
    CHECK(fopen_s(&stream, argv[1], "w+b") == 0);
#else
    stream = fopen(argv[1], "w+b");
#endif
    CHECK(stream != NULL);
    CHECK(fwrite("AbC", 1, 3, stream) == 3 && fflush(stream) == 0);
    gm_evidence in = {.stream = stream, .path = argv[1], .query = "abc", .radius = 1};
    CHECK(gm_stamp_file(stream, &in.before));
    gm_match hit = {.length = 3, .observed = (const uint8_t *)"abc"};
    CHECK(!gm_show_match(&in, &hit, NULL));
    CHECK(ftell(stream) == 3);
    hit.observed = (const uint8_t *)"AbC";
    CHECK(gm_show_match(&in, &hit, NULL));
    CHECK(fputc('!', stream) != EOF && fflush(stream) == 0);
    CHECK(!gm_unchanged(stream, &in.before));
    CHECK(!gm_show_match(&in, &hit, NULL));
    CHECK(fclose(stream) == 0);
    return 0;
}
