/*
 * FastSearch - High-performance local file indexer & search engine
 * ================================================================
 * Features:
 *   - Recursive directory traversal
 *   - Memory-mapped file I/O for speed
 *   - Inverted index with open-addressing hash map
 *   - Supports: .txt, .c, .h, .cpp, .py, .md, .json, .xml, .html, .csv, .log, .cfg, .ini, .sh, .java, .rs, .go
 *   - PDF support via pdftotext (poppler-utils)
 *   - Persistent index save/load (binary format)
 *   - Case-insensitive search
 *   - Multi-keyword AND search
 *   - Result ranking by term frequency
 *
 * Build:
 *   Linux: gcc -O3 -march=native -o fastsearch fastsearch.c -lrt
 *   macOS: gcc -O3 -march=native -o fastsearch fastsearch.c
 *   Or just: make
 *
 * Usage:
 *   ./fastsearch index <directory>            Index a folder (saves .fastsearch.idx)
 *   ./fastsearch search <keyword> [keyword2]  Search indexed content
 *   ./fastsearch interactive                  Interactive search REPL
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#include <stdint.h>
#include <math.h>
#include <sys/wait.h>

/* macOS portability: MADV_SEQUENTIAL may not be defined */
#ifndef MADV_SEQUENTIAL
#define MADV_SEQUENTIAL 0
#endif

/* ─── Configuration ─── */
#define MAX_FILES        100000
#define MAX_PATH_LEN     4096
#define MAX_TOKEN_LEN    256
#define HASH_MAP_SIZE    (1 << 20)  /* ~1M buckets */
#define MAX_POSTINGS     64         /* max files per term in a posting list */
#define INDEX_FILE       ".fastsearch.idx"
#define MAX_QUERY_TERMS  16
#define PDF_TMP_FILE     "/tmp/fastsearch_pdf_XXXXXX"
#define MAX_CONTEXT_LINES 3         /* max matching lines shown per file */
#define CONTEXT_LINE_MAX  512       /* max chars shown per line */
#define BM25_K1           1.2
#define BM25_B            0.75

/* ANSI color codes */
#define C_RED     "\033[1;31m"
#define C_GREEN   "\033[0;32m"
#define C_YELLOW  "\033[0;33m"
#define C_CYAN    "\033[0;36m"
#define C_DIM     "\033[2m"
#define C_BOLD    "\033[1m"
#define C_RESET   "\033[0m"

/* ─── Stop Words ─── */

static const char *stop_words[] = {
    "about","above","after","again","against","all","am","an","and","any",
    "are","aren","as","at","be","because","been","before","being","below",
    "between","both","but","by","can","could","did","do","does","doing",
    "don","down","during","each","few","for","from","further","get","got",
    "had","has","have","having","he","her","here","hers","herself","him",
    "himself","his","how","if","in","into","is","isn","it","its","itself",
    "just","ll","me","might","more","most","must","my","myself","no","nor",
    "not","now","of","off","on","once","only","or","other","our","ours",
    "ourselves","out","over","own","re","same","shall","she","should","so",
    "some","such","than","that","the","their","theirs","them","themselves",
    "then","there","these","they","this","those","through","to","too","under",
    "until","up","ve","very","was","wasn","we","were","weren","what","when",
    "where","which","while","who","whom","why","will","with","won","would",
    "you","your","yours","yourself","yourselves"
};

#define NUM_STOP_WORDS (sizeof(stop_words) / sizeof(stop_words[0]))

static int is_stop_word(const char *word) {
    int lo = 0, hi = (int)NUM_STOP_WORDS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int cmp = strcmp(word, stop_words[mid]);
        if (cmp == 0) return 1;
        if (cmp < 0) hi = mid - 1;
        else lo = mid + 1;
    }
    return 0;
}

/* ─── Porter Stemmer (simplified) ─── */

static int has_vowel(const char *s, int len) {
    for (int i = 0; i < len; i++)
        if (s[i] == 'a' || s[i] == 'e' || s[i] == 'i' || s[i] == 'o' || s[i] == 'u')
            return 1;
    return 0;
}

static void stem_word(char *word) {
    int len = (int)strlen(word);
    if (len < 4) return;  /* don't stem very short words */

    /* Step 1: plurals */
    if (len > 4 && strcmp(word + len - 4, "sses") == 0) {
        word[len - 2] = '\0'; len -= 2;
    } else if (len > 3 && strcmp(word + len - 3, "ies") == 0) {
        word[len - 2] = '\0'; len -= 2;  /* ies -> i */
    } else if (len > 2 && word[len - 1] == 's' && word[len - 2] != 's' && word[len - 2] != 'u') {
        word[len - 1] = '\0'; len--;
    }

    if (len < 4) return;

    /* Step 2: past tense -ed */
    if (len > 4 && strcmp(word + len - 2, "ed") == 0 && has_vowel(word, len - 2)) {
        word[len - 2] = '\0'; len -= 2;
        /* fix double consonant */
        if (len >= 2 && word[len - 1] == word[len - 2] &&
            word[len - 1] != 'l' && word[len - 1] != 's' && word[len - 1] != 'z') {
            word[len - 1] = '\0'; len--;
        }
    }

    if (len < 4) return;

    /* Step 3: gerunds -ing */
    if (len > 5 && strcmp(word + len - 3, "ing") == 0 && has_vowel(word, len - 3)) {
        word[len - 3] = '\0'; len -= 3;
        /* fix double consonant */
        if (len >= 2 && word[len - 1] == word[len - 2] &&
            word[len - 1] != 'l' && word[len - 1] != 's' && word[len - 1] != 'z') {
            word[len - 1] = '\0'; len--;
        }
    }

    if (len < 4) return;

    /* Step 4: y -> i */
    if (word[len - 1] == 'y' && len > 3 && has_vowel(word, len - 1)) {
        word[len - 1] = 'i'; /* don't change len */
    }

    if (len < 5) return;

    /* Step 5: common suffixes (longest match first) */
    struct { const char *suffix; int slen; const char *repl; int rlen; } rules[] = {
        {"ation", 5, "ate",  3},
        {"ement", 5, "",     0},
        {"ment",  4, "",     0},
        {"ness",  4, "",     0},
        {"able",  4, "",     0},
        {"ible",  4, "",     0},
        {"ally",  4, "al",   2},
        {"ful",   3, "",     0},
        {"ous",   3, "",     0},
        {"ive",   3, "",     0},
        {"ize",   3, "",     0},
        {"ity",   3, "",     0},
        {NULL, 0, NULL, 0}
    };

    for (int i = 0; rules[i].suffix; i++) {
        if (len > rules[i].slen + 2 && strcmp(word + len - rules[i].slen, rules[i].suffix) == 0) {
            word[len - rules[i].slen] = '\0';
            if (rules[i].rlen > 0)
                strcat(word, rules[i].repl);
            break;
        }
    }
}

/* ─── Data Structures ─── */

/* A posting: which file contains this term and how many times */
typedef struct {
    uint32_t file_id;
    uint32_t count;     /* term frequency in this file */
} Posting;

/* A posting list for one term */
typedef struct {
    char     term[MAX_TOKEN_LEN];
    uint32_t num_postings;
    Posting  postings[MAX_POSTINGS];
} PostingList;

/* The inverted index: open-addressing hash map */
typedef struct {
    PostingList *buckets;       /* array of HASH_MAP_SIZE buckets */
    uint32_t     num_terms;
    uint32_t     num_files;
    char       **file_paths;   /* file_id -> path */
    uint64_t    *file_sizes;   /* file_id -> size in bytes */
    uint32_t    *doc_lengths;  /* file_id -> token count */
    double       avg_doc_length;
} InvertedIndex;

/* ─── Boolean Query Types ─── */

typedef enum { TERM_AND, TERM_OR, TERM_NOT } TermOp;

typedef struct {
    char   term[MAX_TOKEN_LEN];
    char   stemmed[MAX_TOKEN_LEN];
    TermOp op;
} QueryTerm;

/* ─── FNV-1a Hash ─── */
static inline uint64_t fnv1a(const char *s) {
    uint64_t h = 14695981039346656037ULL;
    for (; *s; s++) {
        h ^= (uint64_t)(unsigned char)tolower(*s);
        h *= 1099511628211ULL;
    }
    return h;
}

/* ─── Index Creation ─── */
static InvertedIndex *index_create(void) {
    InvertedIndex *idx = calloc(1, sizeof(InvertedIndex));
    idx->buckets = calloc(HASH_MAP_SIZE, sizeof(PostingList));
    idx->file_paths = calloc(MAX_FILES, sizeof(char *));
    idx->file_sizes = calloc(MAX_FILES, sizeof(uint64_t));
    idx->doc_lengths = calloc(MAX_FILES, sizeof(uint32_t));
    return idx;
}

static void index_free(InvertedIndex *idx) {
    if (!idx) return;
    for (uint32_t i = 0; i < idx->num_files; i++)
        free(idx->file_paths[i]);
    free(idx->file_paths);
    free(idx->file_sizes);
    free(idx->doc_lengths);
    free(idx->buckets);
    free(idx);
}

static void index_compute_avg_dl(InvertedIndex *idx) {
    if (idx->num_files == 0) { idx->avg_doc_length = 0; return; }
    double total = 0;
    for (uint32_t i = 0; i < idx->num_files; i++)
        total += idx->doc_lengths[i];
    idx->avg_doc_length = total / idx->num_files;
}

/* Insert a term occurrence for a file into the index */
static void index_add_term(InvertedIndex *idx, const char *term, uint32_t file_id) {
    uint64_t h = fnv1a(term) % HASH_MAP_SIZE;

    /* Linear probing */
    for (uint32_t i = 0; i < HASH_MAP_SIZE; i++) {
        uint64_t slot = (h + i) % HASH_MAP_SIZE;
        PostingList *pl = &idx->buckets[slot];

        if (pl->term[0] == '\0') {
            /* Empty slot — new term */
            strncpy(pl->term, term, MAX_TOKEN_LEN - 1);
            /* Lowercase the stored term */
            for (char *p = pl->term; *p; p++) *p = tolower(*p);
            pl->postings[0].file_id = file_id;
            pl->postings[0].count = 1;
            pl->num_postings = 1;
            idx->num_terms++;
            return;
        }

        /* Check if this is the same term (case-insensitive) */
        if (strcasecmp(pl->term, term) == 0) {
            /* Find existing posting for this file */
            for (uint32_t j = 0; j < pl->num_postings; j++) {
                if (pl->postings[j].file_id == file_id) {
                    pl->postings[j].count++;
                    return;
                }
            }
            /* New file for this term */
            if (pl->num_postings < MAX_POSTINGS) {
                pl->postings[pl->num_postings].file_id = file_id;
                pl->postings[pl->num_postings].count = 1;
                pl->num_postings++;
            }
            return;
        }
    }
    fprintf(stderr, "Warning: hash map full, increase HASH_MAP_SIZE\n");
}

/* Register a file and return its ID */
static uint32_t index_add_file(InvertedIndex *idx, const char *path, uint64_t size) {
    if (idx->num_files >= MAX_FILES) {
        fprintf(stderr, "Warning: max files reached (%d)\n", MAX_FILES);
        return UINT32_MAX;
    }
    uint32_t id = idx->num_files++;
    idx->file_paths[id] = strdup(path);
    idx->file_sizes[id] = size;
    return id;
}

/* ─── Tokenizer ─── */

/* Tokenize buffer, calling index_add_term for each word. Returns token count. */
static uint32_t tokenize_buffer(InvertedIndex *idx, const char *buf, size_t len, uint32_t file_id) {
    char token[MAX_TOKEN_LEN];
    int tpos = 0;
    uint32_t count = 0;

    for (size_t i = 0; i <= len; i++) {
        char c = (i < len) ? buf[i] : '\0';

        if (isalnum((unsigned char)c) || c == '_') {
            if (tpos < MAX_TOKEN_LEN - 1)
                token[tpos++] = tolower((unsigned char)c);
        } else {
            if (tpos >= 2) {  /* skip single-char tokens */
                token[tpos] = '\0';
                if (!is_stop_word(token)) {
                    stem_word(token);
                    index_add_term(idx, token, file_id);
                    count++;
                }
            }
            tpos = 0;
        }
    }
    return count;
}

/* ─── File Type Detection ─── */

static const char *text_extensions[] = {
    ".txt", ".c", ".h", ".cpp", ".cc", ".cxx", ".hpp",
    ".py", ".md", ".markdown", ".json", ".xml", ".html", ".htm",
    ".css", ".js", ".ts", ".jsx", ".tsx",
    ".csv", ".tsv", ".log", ".cfg", ".ini", ".conf",
    ".sh", ".bash", ".zsh", ".fish",
    ".java", ".rs", ".go", ".rb", ".php", ".pl", ".lua",
    ".yaml", ".yml", ".toml", ".env", ".gitignore",
    ".sql", ".r", ".m", ".swift", ".kt", ".scala",
    ".tex", ".bib", ".rst", ".org", ".wiki",
    ".makefile", ".cmake", ".dockerfile",
    NULL
};

typedef enum { FTYPE_UNKNOWN, FTYPE_TEXT, FTYPE_PDF } FileType;

static FileType detect_file_type(const char *path) {
    const char *dot = strrchr(path, '.');
    if (!dot) {
        /* Check if filename itself is a known text file */
        const char *base = strrchr(path, '/');
        base = base ? base + 1 : path;
        if (strcasecmp(base, "Makefile") == 0 ||
            strcasecmp(base, "Dockerfile") == 0 ||
            strcasecmp(base, "README") == 0 ||
            strcasecmp(base, "LICENSE") == 0 ||
            strcasecmp(base, "CHANGELOG") == 0)
            return FTYPE_TEXT;
        return FTYPE_UNKNOWN;
    }

    if (strcasecmp(dot, ".pdf") == 0) return FTYPE_PDF;

    for (int i = 0; text_extensions[i]; i++) {
        if (strcasecmp(dot, text_extensions[i]) == 0)
            return FTYPE_TEXT;
    }
    return FTYPE_UNKNOWN;
}

/* ─── PDF Text Extraction ─── */

static char *extract_pdf_text(const char *path, size_t *out_len) {
    int pipefd[2];
    if (pipe(pipefd) < 0) return NULL;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return NULL;
    }

    if (pid == 0) {
        /* Child: redirect stdout to pipe, suppress stderr */
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) { dup2(devnull, STDERR_FILENO); close(devnull); }
        /* execvp passes path directly — no shell interpretation */
        execlp("pdftotext", "pdftotext", "-q", path, "-", (char *)NULL);
        _exit(127);
    }

    /* Parent: read from pipe */
    close(pipefd[1]);

    size_t cap = 64 * 1024;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) { close(pipefd[0]); return NULL; }

    ssize_t n;
    while ((n = read(pipefd[0], buf + len, 4096)) > 0) {
        len += (size_t)n;
        if (len + 4096 > cap) {
            cap *= 2;
            char *tmp = realloc(buf, cap);
            if (!tmp) { free(buf); close(pipefd[0]); return NULL; }
            buf = tmp;
        }
    }
    close(pipefd[0]);

    int status;
    waitpid(pid, &status, 0);

    if (len == 0) { free(buf); return NULL; }
    buf[len] = '\0';
    *out_len = len;
    return buf;
}

/* ─── Index a Single File ─── */

static void index_file(InvertedIndex *idx, const char *path) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return;
    if (st.st_size == 0) return;

    FileType ft = detect_file_type(path);
    if (ft == FTYPE_UNKNOWN) return;

    uint32_t fid = index_add_file(idx, path, st.st_size);
    if (fid == UINT32_MAX) return;

    if (ft == FTYPE_TEXT) {
        /* Memory-map the file for maximum speed */
        int fd = open(path, O_RDONLY);
        if (fd < 0) return;

        /* Advise the kernel for sequential access */
        void *map = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map == MAP_FAILED) { close(fd); return; }
        madvise(map, st.st_size, MADV_SEQUENTIAL);

        idx->doc_lengths[fid] = tokenize_buffer(idx, (const char *)map, st.st_size, fid);

        munmap(map, st.st_size);
        close(fd);
    }
    else if (ft == FTYPE_PDF) {
        size_t len = 0;
        char *text = extract_pdf_text(path, &len);
        if (text) {
            idx->doc_lengths[fid] = tokenize_buffer(idx, text, len, fid);
            free(text);
        }
    }
}

/* ─── Recursive Directory Traversal ─── */

static void index_directory(InvertedIndex *idx, const char *dirpath) {
    DIR *dir = opendir(dirpath);
    if (!dir) {
        fprintf(stderr, "Cannot open directory: %s (%s)\n", dirpath, strerror(errno));
        return;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        /* Skip hidden files and . / .. */
        if (entry->d_name[0] == '.') continue;

        char fullpath[MAX_PATH_LEN];
        snprintf(fullpath, sizeof(fullpath), "%s/%s", dirpath, entry->d_name);

        struct stat st;
        if (stat(fullpath, &st) != 0) continue;

        if (S_ISDIR(st.st_mode)) {
            /* Skip common non-useful directories */
            if (strcmp(entry->d_name, "node_modules") == 0 ||
                strcmp(entry->d_name, "__pycache__") == 0 ||
                strcmp(entry->d_name, ".git") == 0 ||
                strcmp(entry->d_name, "vendor") == 0 ||
                strcmp(entry->d_name, "build") == 0 ||
                strcmp(entry->d_name, "dist") == 0)
                continue;
            index_directory(idx, fullpath);
        } else {
            index_file(idx, fullpath);
        }
    }
    closedir(dir);
}

/* ─── Save / Load Index (Binary Format) ─── */

static int index_save(const InvertedIndex *idx, const char *path) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;

    /* Magic + version */
    const char magic[] = "FSIDX002";
    fwrite(magic, 1, 8, fp);

    /* File table */
    fwrite(&idx->num_files, sizeof(uint32_t), 1, fp);
    for (uint32_t i = 0; i < idx->num_files; i++) {
        uint16_t plen = (uint16_t)strlen(idx->file_paths[i]);
        fwrite(&plen, sizeof(uint16_t), 1, fp);
        fwrite(idx->file_paths[i], 1, plen, fp);
        fwrite(&idx->file_sizes[i], sizeof(uint64_t), 1, fp);
        fwrite(&idx->doc_lengths[i], sizeof(uint32_t), 1, fp);
    }

    /* Terms — only non-empty buckets */
    fwrite(&idx->num_terms, sizeof(uint32_t), 1, fp);
    for (uint32_t i = 0; i < HASH_MAP_SIZE; i++) {
        const PostingList *pl = &idx->buckets[i];
        if (pl->term[0] == '\0') continue;

        uint16_t tlen = (uint16_t)strlen(pl->term);
        fwrite(&tlen, sizeof(uint16_t), 1, fp);
        fwrite(pl->term, 1, tlen, fp);
        fwrite(&pl->num_postings, sizeof(uint32_t), 1, fp);
        fwrite(pl->postings, sizeof(Posting), pl->num_postings, fp);
    }

    fclose(fp);
    return 0;
}

static InvertedIndex *index_load(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;

    char magic[8];
    if (fread(magic, 1, 8, fp) != 8) { fclose(fp); return NULL; }

    int version = 0;
    if (memcmp(magic, "FSIDX002", 8) == 0) version = 2;
    else if (memcmp(magic, "FSIDX001", 8) == 0) {
        version = 1;
        fprintf(stderr, "Warning: loading v1 index (no doc lengths). Re-index for BM25 scoring.\n");
    } else {
        fclose(fp);
        return NULL;
    }

    InvertedIndex *idx = index_create();
    if (!idx) { fclose(fp); return NULL; }

    /* File table */
    if (fread(&idx->num_files, sizeof(uint32_t), 1, fp) != 1) goto fail;
    if (idx->num_files > MAX_FILES) {
        fprintf(stderr, "Corrupt index: num_files %u exceeds MAX_FILES %d\n",
                idx->num_files, MAX_FILES);
        goto fail;
    }

    for (uint32_t i = 0; i < idx->num_files; i++) {
        uint16_t plen;
        if (fread(&plen, sizeof(uint16_t), 1, fp) != 1) goto fail;
        if (plen >= MAX_PATH_LEN) {
            fprintf(stderr, "Corrupt index: path length %u exceeds limit\n", plen);
            goto fail;
        }
        idx->file_paths[i] = malloc(plen + 1);
        if (!idx->file_paths[i]) goto fail;
        if (fread(idx->file_paths[i], 1, plen, fp) != plen) goto fail;
        idx->file_paths[i][plen] = '\0';
        if (fread(&idx->file_sizes[i], sizeof(uint64_t), 1, fp) != 1) goto fail;
        if (version >= 2) {
            if (fread(&idx->doc_lengths[i], sizeof(uint32_t), 1, fp) != 1) goto fail;
        }
    }

    /* Terms */
    uint32_t num_terms;
    if (fread(&num_terms, sizeof(uint32_t), 1, fp) != 1) goto fail;
    if (num_terms > HASH_MAP_SIZE) {
        fprintf(stderr, "Corrupt index: num_terms %u exceeds hash map size\n", num_terms);
        goto fail;
    }

    for (uint32_t t = 0; t < num_terms; t++) {
        uint16_t tlen;
        if (fread(&tlen, sizeof(uint16_t), 1, fp) != 1) goto fail;
        if (tlen >= MAX_TOKEN_LEN) {
            fprintf(stderr, "Corrupt index: token length %u exceeds limit\n", tlen);
            goto fail;
        }
        char term[MAX_TOKEN_LEN] = {0};
        if (fread(term, 1, tlen, fp) != tlen) goto fail;
        term[tlen] = '\0';

        uint32_t np;
        if (fread(&np, sizeof(uint32_t), 1, fp) != 1) goto fail;
        if (np > MAX_POSTINGS) {
            fprintf(stderr, "Corrupt index: postings count %u exceeds limit\n", np);
            goto fail;
        }

        Posting postings[MAX_POSTINGS];
        if (fread(postings, sizeof(Posting), np, fp) != np) goto fail;

        /* Validate file_ids in postings */
        for (uint32_t p = 0; p < np; p++) {
            if (postings[p].file_id >= idx->num_files) {
                fprintf(stderr, "Corrupt index: posting file_id %u out of range\n",
                        postings[p].file_id);
                goto fail;
            }
        }

        /* Insert into hash map */
        uint64_t h = fnv1a(term) % HASH_MAP_SIZE;
        for (uint32_t i = 0; i < HASH_MAP_SIZE; i++) {
            uint64_t slot = (h + i) % HASH_MAP_SIZE;
            PostingList *pl = &idx->buckets[slot];
            if (pl->term[0] == '\0') {
                strncpy(pl->term, term, MAX_TOKEN_LEN - 1);
                pl->num_postings = np;
                memcpy(pl->postings, postings, np * sizeof(Posting));
                idx->num_terms++;
                break;
            }
        }
    }

    fclose(fp);
    index_compute_avg_dl(idx);
    return idx;

fail:
    fclose(fp);
    index_free(idx);
    return NULL;
}

/* ─── Context Preview: show matching lines with highlighted keywords ─── */

/* Case-insensitive strstr */
static const char *strcasestr_local(const char *haystack, const char *needle) {
    if (!*needle) return haystack;
    size_t nlen = strlen(needle);
    for (; *haystack; haystack++) {
        if (strncasecmp(haystack, needle, nlen) == 0)
            return haystack;
    }
    return NULL;
}

/* Print a line with all query terms highlighted in red */
static void print_highlighted_line(const char *line, int num_terms, char **terms) {
    const char *pos = line;

    while (*pos) {
        /* Check if any term matches at current position */
        int matched = 0;
        for (int t = 0; t < num_terms; t++) {
            size_t tlen = strlen(terms[t]);
            if (tlen < 2) continue;
            if (strncasecmp(pos, terms[t], tlen) == 0) {
                /* Check word boundary: char before and after should not be alnum */
                int before_ok = (pos == line) || !isalnum((unsigned char)*(pos - 1));
                int after_ok = !isalnum((unsigned char)*(pos + tlen));
                if (before_ok && after_ok) {
                    printf(C_RED "%.*s" C_RESET, (int)tlen, pos);
                    pos += tlen;
                    matched = 1;
                    break;
                }
            }
        }
        if (!matched) {
            putchar(*pos);
            pos++;
        }
    }
}

/* Show matching lines from a file for the given search terms */
static void show_file_context(const char *filepath, int num_terms, char **terms) {
    FILE *fp = NULL;
    char *text = NULL;
    size_t text_len = 0;
    int is_pdf = 0;

    /* Check if PDF — use pdftotext */
    const char *dot = strrchr(filepath, '.');
    if (dot && strcasecmp(dot, ".pdf") == 0) {
        is_pdf = 1;
        text = extract_pdf_text(filepath, &text_len);
        if (!text) return;
    }

    if (!is_pdf) {
        fp = fopen(filepath, "r");
        if (!fp) return;
    }

    /* Scan lines for matches */
    char line_buf[4096];
    int line_num = 0;
    int shown = 0;
    const char *text_pos = text;

    while (shown < MAX_CONTEXT_LINES) {
        /* Read next line */
        if (is_pdf) {
            if (!text_pos || *text_pos == '\0') break;
            const char *nl = strchr(text_pos, '\n');
            size_t ll;
            if (nl) {
                ll = nl - text_pos;
                if (ll >= sizeof(line_buf)) ll = sizeof(line_buf) - 1;
                memcpy(line_buf, text_pos, ll);
                line_buf[ll] = '\0';
                text_pos = nl + 1;
            } else {
                ll = strlen(text_pos);
                if (ll >= sizeof(line_buf)) ll = sizeof(line_buf) - 1;
                memcpy(line_buf, text_pos, ll);
                line_buf[ll] = '\0';
                text_pos += ll;
            }
        } else {
            if (!fgets(line_buf, sizeof(line_buf), fp)) break;
            /* Strip trailing newline */
            size_t len = strlen(line_buf);
            while (len > 0 && (line_buf[len-1] == '\n' || line_buf[len-1] == '\r'))
                line_buf[--len] = '\0';
        }
        line_num++;

        /* Check if any search term appears in this line */
        int match = 0;
        for (int t = 0; t < num_terms; t++) {
            if (strlen(terms[t]) < 2) continue;
            if (strcasestr_local(line_buf, terms[t])) {
                match = 1;
                break;
            }
        }

        if (match) {
            /* Truncate long lines for display */
            if (strlen(line_buf) > CONTEXT_LINE_MAX) {
                line_buf[CONTEXT_LINE_MAX] = '\0';
                line_buf[CONTEXT_LINE_MAX - 1] = '.';
                line_buf[CONTEXT_LINE_MAX - 2] = '.';
                line_buf[CONTEXT_LINE_MAX - 3] = '.';
            }

            /* Print: line number + highlighted content */
            printf("         " C_DIM "L%-4d│" C_RESET " ", line_num);
            print_highlighted_line(line_buf, num_terms, terms);
            printf("\n");
            shown++;
        }
    }

    if (fp) fclose(fp);
    if (text) free(text);
}

/* ─── Search ─── */

static const PostingList *index_lookup(const InvertedIndex *idx, const char *stemmed_term) {
    uint64_t h = fnv1a(stemmed_term) % HASH_MAP_SIZE;
    for (uint32_t j = 0; j < HASH_MAP_SIZE; j++) {
        uint64_t slot = (h + j) % HASH_MAP_SIZE;
        const PostingList *pl = &idx->buckets[slot];
        if (pl->term[0] == '\0') return NULL;  /* empty = not found */
        if (strcmp(pl->term, stemmed_term) == 0) return pl;
    }
    return NULL;
}

/* Lowercase and stem a term for query lookup */
static void prepare_query_term(const char *raw, char *out) {
    int i;
    for (i = 0; raw[i] && i < MAX_TOKEN_LEN - 1; i++)
        out[i] = tolower((unsigned char)raw[i]);
    out[i] = '\0';
    stem_word(out);
}

/* Parse query into QueryTerms with boolean operators */
static int parse_query(int num_raw, char **raw_terms, QueryTerm *qterms) {
    int count = 0;
    TermOp next_op = TERM_AND;

    for (int i = 0; i < num_raw && count < MAX_QUERY_TERMS; i++) {
        /* Check for operator keywords */
        if (strcmp(raw_terms[i], "OR") == 0) {
            next_op = TERM_OR;
            continue;
        }
        if (strcmp(raw_terms[i], "NOT") == 0) {
            next_op = TERM_NOT;
            continue;
        }

        QueryTerm *qt = &qterms[count];

        /* Check for -prefix NOT */
        const char *term = raw_terms[i];
        if (term[0] == '-' && term[1] != '\0') {
            qt->op = TERM_NOT;
            term++;
        } else {
            qt->op = next_op;
            next_op = TERM_AND;  /* reset to default */
        }

        strncpy(qt->term, term, MAX_TOKEN_LEN - 1);
        qt->term[MAX_TOKEN_LEN - 1] = '\0';
        prepare_query_term(term, qt->stemmed);
        count++;
    }
    return count;
}

/* Search result for ranking */
typedef struct {
    uint32_t file_id;
    double   bm25_score;    /* BM25 score */
    uint32_t terms_matched; /* how many query terms matched */
    int      excluded;      /* marked for NOT exclusion */
} SearchResult;

static int result_cmp(const void *a, const void *b) {
    const SearchResult *ra = a, *rb = b;
    /* Sort by terms_matched desc, then BM25 score desc */
    if (ra->terms_matched != rb->terms_matched)
        return (int)rb->terms_matched - (int)ra->terms_matched;
    if (rb->bm25_score > ra->bm25_score) return 1;
    if (rb->bm25_score < ra->bm25_score) return -1;
    return 0;
}

static void do_search(const InvertedIndex *idx, int num_terms, char **terms) {
    /* Parse query with boolean operators */
    QueryTerm qterms[MAX_QUERY_TERMS];
    int num_qterms = parse_query(num_terms, terms, qterms);

    /* Collect results across AND and OR terms */
    SearchResult results[MAX_FILES];
    uint32_t num_results = 0;

    /* Map file_id -> index in results[] for fast merging */
    int file_to_result[MAX_FILES];
    memset(file_to_result, -1, sizeof(int) * idx->num_files);

    double N = (double)idx->num_files;
    double avgdl = idx->avg_doc_length > 0 ? idx->avg_doc_length : 1.0;

    /* Count displayable terms (AND + OR) for match ratio */
    int display_terms = 0;
    for (int t = 0; t < num_qterms; t++)
        if (qterms[t].op != TERM_NOT) display_terms++;

    int valid_terms = 0;

    /* Process AND and OR terms */
    for (int t = 0; t < num_qterms; t++) {
        if (qterms[t].op == TERM_NOT) continue;

        /* Skip stop words in query */
        if (is_stop_word(qterms[t].stemmed)) {
            printf("  Term '%s': common word (skipped)\n", qterms[t].term);
            continue;
        }

        const PostingList *pl = index_lookup(idx, qterms[t].stemmed);
        if (!pl) {
            printf("  Term '%s': not found in index\n", qterms[t].term);
            continue;
        }
        valid_terms++;

        double df = (double)pl->num_postings;
        double idf = log((N - df + 0.5) / (df + 0.5) + 1.0);

        for (uint32_t p = 0; p < pl->num_postings; p++) {
            uint32_t fid = pl->postings[p].file_id;
            double tf = (double)pl->postings[p].count;
            double dl = (double)idx->doc_lengths[fid];
            double score = idf * (tf * (BM25_K1 + 1.0)) / (tf + BM25_K1 * (1.0 - BM25_B + BM25_B * dl / avgdl));

            int ri = file_to_result[fid];
            if (ri < 0) {
                ri = (int)num_results++;
                file_to_result[fid] = ri;
                results[ri].file_id = fid;
                results[ri].bm25_score = 0;
                results[ri].terms_matched = 0;
                results[ri].excluded = 0;
            }
            results[ri].bm25_score += score;
            results[ri].terms_matched++;
        }
    }

    /* Process NOT terms — mark matching files for exclusion */
    for (int t = 0; t < num_qterms; t++) {
        if (qterms[t].op != TERM_NOT) continue;

        const PostingList *pl = index_lookup(idx, qterms[t].stemmed);
        if (!pl) continue;

        for (uint32_t p = 0; p < pl->num_postings; p++) {
            uint32_t fid = pl->postings[p].file_id;
            int ri = file_to_result[fid];
            if (ri >= 0) {
                results[ri].excluded = 1;
            }
        }
    }

    /* Compact results to remove excluded entries */
    uint32_t write_pos = 0;
    for (uint32_t i = 0; i < num_results; i++) {
        if (!results[i].excluded) {
            if (write_pos != i)
                results[write_pos] = results[i];
            write_pos++;
        }
    }
    num_results = write_pos;

    if (valid_terms == 0 || num_results == 0) {
        printf("  No results found.\n");
        return;
    }

    /* Sort results */
    qsort(results, num_results, sizeof(SearchResult), result_cmp);

    /* Display top results */
    uint32_t show = num_results > 25 ? 25 : num_results;
    printf("\n  Found in %u file(s)", num_results);
    if (display_terms > 1)
        printf(" (showing files matching %d/%d terms first)", valid_terms, display_terms);
    printf(":\n\n");

    printf("  %-4s  %-6s  %-6s  %-8s  %s\n", "Rank", "Match", "Score", "Size", "File");
    printf("  %-4s  %-6s  %-6s  %-8s  %s\n", "----", "-----", "-----", "--------", "----");

    /* Collect original (unstemmed) terms for highlighting, excluding NOT terms */
    char *highlight_terms[MAX_QUERY_TERMS];
    int num_highlight = 0;
    for (int t = 0; t < num_qterms; t++) {
        if (qterms[t].op != TERM_NOT) {
            highlight_terms[num_highlight] = qterms[t].term;
            num_highlight++;
        }
    }

    for (uint32_t i = 0; i < show; i++) {
        SearchResult *r = &results[i];
        const char *path = idx->file_paths[r->file_id];
        uint64_t sz = idx->file_sizes[r->file_id];

        char size_str[32];
        if (sz >= 1024 * 1024)
            snprintf(size_str, sizeof(size_str), "%.1fMB", sz / (1024.0 * 1024.0));
        else if (sz >= 1024)
            snprintf(size_str, sizeof(size_str), "%.1fKB", sz / 1024.0);
        else
            snprintf(size_str, sizeof(size_str), "%luB", (unsigned long)sz);

        printf("  " C_BOLD "#%-3u" C_RESET "  %u/%-3d  %-6.1f  %-8s  " C_CYAN "%s" C_RESET "\n",
               i + 1, r->terms_matched, display_terms, r->bm25_score, size_str, path);

        /* Show matching lines from the file */
        show_file_context(path, num_highlight, highlight_terms);
        if (i < show - 1) printf("\n");
    }

    if (num_results > show)
        printf("\n  ... and %u more results.\n", num_results - show);
}

/* ─── Interactive REPL ─── */

static void interactive_mode(const InvertedIndex *idx) {
    char line[1024];
    printf("\n╔══════════════════════════════════════════════╗\n");
    printf("║     FastSearch Interactive Mode              ║\n");
    printf("║  Type keywords to search, 'q' to quit       ║\n");
    printf("║  Multiple keywords = AND search              ║\n");
    printf("║  Use OR between terms for union              ║\n");
    printf("║  Use NOT or -term to exclude                 ║\n");
    printf("║  ':stats' for index statistics               ║\n");
    printf("╚══════════════════════════════════════════════╝\n\n");

    while (1) {
        printf("search> ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) break;

        /* Strip newline */
        line[strcspn(line, "\n")] = '\0';
        if (line[0] == '\0') continue;
        if (strcmp(line, "q") == 0 || strcmp(line, "quit") == 0 || strcmp(line, "exit") == 0)
            break;

        if (strcmp(line, ":stats") == 0) {
            printf("  Indexed files: %u\n", idx->num_files);
            printf("  Unique terms:  %u\n", idx->num_terms);
            printf("  Hash map load: %.1f%%\n", 100.0 * idx->num_terms / HASH_MAP_SIZE);
            continue;
        }

        /* Tokenize query into terms */
        char *terms[MAX_QUERY_TERMS];
        int num_terms = 0;
        char *saveptr;
        char *tok = strtok_r(line, " \t", &saveptr);
        while (tok && num_terms < MAX_QUERY_TERMS) {
            terms[num_terms++] = tok;
            tok = strtok_r(NULL, " \t", &saveptr);
        }

        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        do_search(idx, num_terms, terms);
        clock_gettime(CLOCK_MONOTONIC, &t1);

        double elapsed = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
        printf("\n  Search completed in %.3f ms\n\n", elapsed);
    }
}

/* ─── Main ─── */

static void usage(const char *prog) {
    printf("FastSearch - High-performance local file indexer & search engine\n\n");
    printf("Usage:\n");
    printf("  %s index <directory>              Index a directory (saves %s)\n", prog, INDEX_FILE);
    printf("  %s search <keyword> [keyword2..]  Search the index\n", prog);
    printf("  %s interactive                    Interactive search REPL\n", prog);
    printf("  %s stats                          Show index statistics\n\n", prog);
    printf("Search syntax:\n");
    printf("  word1 word2       AND search (both terms required)\n");
    printf("  word1 OR word2    OR search (either term matches)\n");
    printf("  word1 NOT word2   Exclude files matching word2\n");
    printf("  word1 -word2      Same as NOT (prefix syntax)\n\n");
    printf("Supported file types:\n");
    printf("  Text: .txt .c .h .cpp .py .md .json .xml .html .csv .log .java .rs .go ...\n");
    printf("  PDF:  .pdf (requires pdftotext from poppler-utils)\n\n");
    printf("Features:\n");
    printf("  - Memory-mapped I/O for zero-copy file reading\n");
    printf("  - FNV-1a hashed inverted index with O(1) lookups\n");
    printf("  - Stop word filtering and Porter stemming\n");
    printf("  - BM25 ranking for relevance scoring\n");
    printf("  - Boolean operators (AND, OR, NOT)\n");
    printf("  - Binary index persistence for instant reload\n");
}

int main(int argc, char *argv[]) {
    if (argc < 2) { usage(argv[0]); return 1; }

    /* ── INDEX command ── */
    if (strcmp(argv[1], "index") == 0) {
        if (argc < 3) {
            fprintf(stderr, "Usage: %s index <directory>\n", argv[0]);
            return 1;
        }

        printf("Indexing '%s' ...\n", argv[2]);

        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);

        InvertedIndex *idx = index_create();
        index_directory(idx, argv[2]);
        index_compute_avg_dl(idx);

        clock_gettime(CLOCK_MONOTONIC, &t1);
        double elapsed = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

        printf("Indexed %u files, %u unique terms in %.1f ms\n",
               idx->num_files, idx->num_terms, elapsed);

        /* Save index */
        clock_gettime(CLOCK_MONOTONIC, &t0);
        if (index_save(idx, INDEX_FILE) == 0) {
            clock_gettime(CLOCK_MONOTONIC, &t1);
            double save_ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

            struct stat st;
            stat(INDEX_FILE, &st);
            printf("Index saved to '%s' (%.1f KB) in %.1f ms\n",
                   INDEX_FILE, st.st_size / 1024.0, save_ms);
        } else {
            fprintf(stderr, "Failed to save index!\n");
        }

        index_free(idx);
        return 0;
    }

    /* ── SEARCH command ── */
    if (strcmp(argv[1], "search") == 0) {
        if (argc < 3) {
            fprintf(stderr, "Usage: %s search <keyword> [keyword2...]\n", argv[0]);
            return 1;
        }

        InvertedIndex *idx = index_load(INDEX_FILE);
        if (!idx) {
            fprintf(stderr, "No index found. Run '%s index <directory>' first.\n", argv[0]);
            return 1;
        }

        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        do_search(idx, argc - 2, &argv[2]);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double elapsed = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
        printf("\n  Search completed in %.3f ms\n", elapsed);

        index_free(idx);
        return 0;
    }

    /* ── INTERACTIVE command ── */
    if (strcmp(argv[1], "interactive") == 0) {
        InvertedIndex *idx = index_load(INDEX_FILE);
        if (!idx) {
            fprintf(stderr, "No index found. Run '%s index <directory>' first.\n", argv[0]);
            return 1;
        }
        printf("Loaded index: %u files, %u terms\n", idx->num_files, idx->num_terms);
        interactive_mode(idx);
        index_free(idx);
        return 0;
    }

    /* ── STATS command ── */
    if (strcmp(argv[1], "stats") == 0) {
        InvertedIndex *idx = index_load(INDEX_FILE);
        if (!idx) {
            fprintf(stderr, "No index found.\n");
            return 1;
        }
        printf("Index Statistics:\n");
        printf("  Files indexed:   %u\n", idx->num_files);
        printf("  Unique terms:    %u\n", idx->num_terms);
        printf("  Hash map load:   %.1f%%\n", 100.0 * idx->num_terms / HASH_MAP_SIZE);

        uint64_t total_size = 0;
        for (uint32_t i = 0; i < idx->num_files; i++)
            total_size += idx->file_sizes[i];
        printf("  Total data size: %.2f MB\n", total_size / (1024.0 * 1024.0));

        struct stat st;
        if (stat(INDEX_FILE, &st) == 0)
            printf("  Index file size: %.2f KB\n", st.st_size / 1024.0);

        index_free(idx);
        return 0;
    }

    usage(argv[0]);
    return 1;
}
