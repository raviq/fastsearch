#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────
# FastSearch Test Suite — 55 automated tests across 11 categories
# Usage: bash test/run_tests.sh
# ─────────────────────────────────────────────────────────────

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BIN="$PROJECT_DIR/fastsearch"
WORKDIR=$(mktemp -d)
CORPUS="$WORKDIR/corpus"

trap 'rm -rf "$WORKDIR"' EXIT

PASS=0
FAIL=0
TOTAL=0

# ─── Colors ─────────────────────────────────────────────────
G="\033[1;32m"; R="\033[1;31m"; Y="\033[1;33m"; B="\033[1;34m"; RST="\033[0m"

# Literal ESC character for matching ANSI codes (portable, no grep -P needed)
ESC=$(printf '\033')

# ─── Assertions ─────────────────────────────────────────────
assert_contains() {
    TOTAL=$((TOTAL+1))
    if echo "$2" | grep -qi "$3"; then
        PASS=$((PASS+1)); printf "  ${G}✓${RST} %s\n" "$1"
    else
        FAIL=$((FAIL+1)); printf "  ${R}✗${RST} %s\n    Expected: '%s'\n" "$1" "$3"
    fi
}

assert_not_contains() {
    TOTAL=$((TOTAL+1))
    if echo "$2" | grep -qi "$3"; then
        FAIL=$((FAIL+1)); printf "  ${R}✗${RST} %s\n    Unexpected: '%s'\n" "$1" "$3"
    else
        PASS=$((PASS+1)); printf "  ${G}✓${RST} %s\n" "$1"
    fi
}

assert_count_gte() {
    TOTAL=$((TOTAL+1))
    local count; count=$(echo "$2" | grep -c "$3" || true)
    if [ "$count" -ge "$4" ]; then
        PASS=$((PASS+1)); printf "  ${G}✓${RST} %s (found %d, need ≥%d)\n" "$1" "$count" "$4"
    else
        FAIL=$((FAIL+1)); printf "  ${R}✗${RST} %s (found %d, need ≥%d)\n" "$1" "$count" "$4"
    fi
}

assert_true() {
    TOTAL=$((TOTAL+1))
    if eval "$2"; then
        PASS=$((PASS+1)); printf "  ${G}✓${RST} %s\n" "$1"
    else
        FAIL=$((FAIL+1)); printf "  ${R}✗${RST} %s\n" "$1"
    fi
}

# ─── Check binary exists ───────────────────────────────────
if [ ! -x "$BIN" ]; then
    echo -e "${R}Error: $BIN not found. Run 'make' first.${RST}"
    exit 1
fi

# ─── Generate test corpus ──────────────────────────────────
mkdir -p "$CORPUS/docs" "$CORPUS/code/c" "$CORPUS/code/python" "$CORPUS/code/js" \
         "$CORPUS/config" "$CORPUS/logs" "$CORPUS/data"

cat > "$CORPUS/docs/architecture.md" << 'EOF'
# System Architecture Overview

## Microservices Design
The platform follows a microservices architecture with event-driven communication.
Each service maintains its own database and communicates through Apache Kafka message queues.
The API gateway handles authentication, rate limiting, and request routing.

## Performance Considerations
Latency is critical for the search pipeline. We use Redis for caching frequently accessed
documents and Elasticsearch for full-text search capabilities. The indexing pipeline
processes approximately 50,000 documents per minute using parallel workers.

## Deployment
All services are containerized using Docker and orchestrated with Kubernetes.
The CI/CD pipeline runs automated tests before deploying to staging and production.
Blue-green deployments ensure zero downtime during releases.

## Security
Authentication uses OAuth 2.0 with JWT tokens. All inter-service communication
is encrypted with mutual TLS. Secrets are managed through HashiCorp Vault.
EOF

cat > "$CORPUS/docs/meeting_notes.txt" << 'EOF'
Meeting Notes - Q4 Planning Session
Date: November 15, 2024
Attendees: Alice, Bob, Charlie, Diana

KEY DECISIONS:
- Budget increased by 15% for cloud infrastructure
- Priority features: real-time analytics dashboard, mobile app redesign
- Hire 3 senior engineers and 2 data scientists
- Migration from PostgreSQL to CockroachDB for horizontal scaling

ACTION ITEMS:
- Alice: Prepare detailed budget breakdown by Friday
- Bob: Draft job descriptions for new positions
- Charlie: Prototype the analytics dashboard
- Diana: Evaluate CockroachDB performance benchmarks

RISKS:
- Database migration could cause temporary performance degradation
- Tight timeline for mobile app redesign before holiday season
EOF

cat > "$CORPUS/docs/api_reference.md" << 'EOF'
# API Reference Documentation

## Authentication
All API requests require a Bearer token in the Authorization header.

### GET /api/v2/search
Full-text search across all indexed documents.

### POST /api/v2/documents
Upload and index a new document. Supports PDF, DOCX, TXT, HTML, Markdown.

### DELETE /api/v2/documents/{id}
Remove a document from the index. Requires admin privileges.

## Rate Limits
- Free tier: 100 requests/hour
- Enterprise: unlimited

## Error Codes
400 Bad Request, 401 Unauthorized, 403 Forbidden, 429 Rate Limited, 500 Server Error
EOF

cat > "$CORPUS/docs/research_paper.txt" << 'EOF'
Title: Efficient Inverted Index Compression for Large-Scale Information Retrieval

Abstract:
This paper presents a novel compression algorithm for inverted indexes that achieves
a 40% reduction in storage while maintaining sub-millisecond query latency.

1. Introduction
Information retrieval systems rely heavily on inverted indexes to efficiently map terms
to the documents containing them.

2. Methodology
Our algorithm operates in three phases:
- Phase 1: Document ID gap encoding using frame-of-reference
- Phase 2: Variable-byte encoding of residuals
- Phase 3: SIMD-accelerated batch decompression using AVX2 instructions

3. Results
On ClueWeb12 (733 million pages), our method achieves:
- Compression ratio: 3.2 bits per posting
- Query latency: 0.8ms average for single-term queries
EOF

cat > "$CORPUS/code/python/search_engine.py" << 'EOF'
"""Search Engine Module - Core indexing and retrieval logic"""
import os, json
from collections import defaultdict

class InvertedIndex:
    def __init__(self):
        self.index = defaultdict(list)
        self.documents = {}

    def add_document(self, doc_id, content, metadata=None):
        tokens = self._tokenize(content)
        self.documents[doc_id] = metadata or {}
        term_freq = defaultdict(int)
        for token in tokens:
            term_freq[token] += 1
        for term, freq in term_freq.items():
            self.index[term].append((doc_id, freq))

    def search(self, query, top_k=10):
        query_tokens = self._tokenize(query)
        scores = defaultdict(float)
        for token in query_tokens:
            if token not in self.index:
                continue
            for doc_id, tf in self.index[token]:
                scores[doc_id] += tf
        return sorted(scores.items(), key=lambda x: x[1], reverse=True)[:top_k]
EOF

cat > "$CORPUS/code/c/hashtable.c" << 'EOF'
/* Robin Hood hash table - high performance with excellent cache behavior */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct { char *key; void *value; uint32_t hash; uint16_t probe_distance; } Entry;
typedef struct { Entry *entries; size_t capacity; size_t size; } HashMap;

static uint32_t hash_fnv1a(const char *key) {
    uint32_t hash = 2166136261u;
    for (; *key; key++) { hash ^= (uint8_t)*key; hash *= 16777619u; }
    return hash;
}

HashMap *hashmap_create(size_t cap) {
    HashMap *map = malloc(sizeof(HashMap));
    map->capacity = cap > 0 ? cap : 16;
    map->entries = calloc(map->capacity, sizeof(Entry));
    map->size = 0;
    return map;
}

void *hashmap_get(HashMap *map, const char *key) {
    uint32_t h = hash_fnv1a(key), idx = h % map->capacity;
    uint16_t dist = 0;
    while (map->entries[idx].key) {
        if (map->entries[idx].hash == h && strcmp(map->entries[idx].key, key) == 0)
            return map->entries[idx].value;
        if (map->entries[idx].probe_distance < dist) break;
        dist++;
        idx = (idx + 1) % map->capacity;
    }
    return NULL;
}
EOF

cat > "$CORPUS/code/js/dashboard.js" << 'EOF'
/** Analytics Dashboard - Real-time search metrics visualization */
class SearchAnalytics {
    constructor(apiEndpoint) {
        this.endpoint = apiEndpoint;
        this.metrics = { totalQueries: 0, avgLatency: 0, cacheHitRate: 0 };
    }
    async connect() {
        this.websocket = new WebSocket(`ws://${this.endpoint}/ws/metrics`);
        this.websocket.onmessage = (event) => {
            const data = JSON.parse(event.data);
            this.updateMetrics(data);
            this.renderDashboard();
        };
    }
    renderDashboard() {
        document.getElementById('avg-latency').textContent = `${this.metrics.avgLatency.toFixed(1)}ms`;
    }
}
const dashboard = new SearchAnalytics('localhost:8080');
dashboard.connect();
EOF

cat > "$CORPUS/config/database.yaml" << 'EOF'
production:
  primary:
    host: db-primary.internal
    port: 5432
    database: search_production
    pool_size: 20
  redis:
    host: redis-cluster.internal
    port: 6379
    max_connections: 100
  elasticsearch:
    hosts: [es-node1:9200, es-node2:9200]
    index_name: documents_v2
    shards: 5
EOF

cat > "$CORPUS/config/nginx.conf" << 'EOF'
worker_processes auto;
events { worker_connections 4096; use epoll; }
http {
    upstream search_backend {
        server 10.0.1.10:8080 weight=3;
        server 10.0.1.11:8080 weight=3;
    }
    server {
        listen 443 ssl http2;
        server_name search.example.com;
        ssl_protocols TLSv1.2 TLSv1.3;
        location /api/ { proxy_pass http://search_backend; }
        location /health { return 200 "OK\n"; }
    }
}
EOF

cat > "$CORPUS/logs/access.log" << 'EOF'
2024-11-15T08:23:14Z INFO  [search] Query: "machine learning tutorial" latency=12ms results=847
2024-11-15T08:23:15Z INFO  [search] Query: "kubernetes deployment" latency=8ms results=234
2024-11-15T08:23:15Z WARN  [cache] Cache miss rate exceeding threshold: 45%
2024-11-15T08:23:16Z INFO  [search] Query: "python database optimization" latency=23ms results=1203
2024-11-15T08:23:17Z ERROR [index] Failed to index document doc_id=98234: timeout after 30s
2024-11-15T08:23:18Z INFO  [search] Query: "api authentication oauth" latency=15ms results=562
2024-11-15T08:23:20Z WARN  [search] Slow query detected: "complex boolean expression" latency=450ms
2024-11-15T08:23:21Z INFO  [search] Query: "elasticsearch cluster performance" latency=11ms results=189
2024-11-15T08:23:22Z ERROR [database] Connection pool exhausted, waiting for available connection
2024-11-15T08:23:24Z INFO  [search] Query: "inverted index compression algorithm" latency=9ms results=76
EOF

cat > "$CORPUS/logs/error.log" << 'EOF'
2024-11-15T03:45:12Z CRITICAL [database] PostgreSQL connection refused: host=db-primary port=5432
2024-11-15T03:45:12Z ERROR   [search] Search service unavailable: database connection failed
2024-11-15T03:45:13Z WARN    [failover] Initiating failover to replica database
2024-11-15T03:45:14Z INFO    [failover] Successfully connected to replica
2024-11-15T03:45:15Z WARN    [search] Running in degraded mode: write operations disabled
2024-11-15T03:47:30Z INFO    [database] Primary database recovered, reconnecting...
2024-11-15T06:12:45Z ERROR   [memory] Heap usage exceeding 90%
2024-11-15T06:12:46Z WARN    [gc] Full GC triggered: pause time 234ms
2024-11-15T09:30:22Z ERROR   [ssl] Certificate expiration warning: expires in 14 days
EOF

cat > "$CORPUS/data/employees.csv" << 'EOF'
id,name,department,role,email,salary,start_date
1,Alice Chen,Engineering,Senior Engineer,alice@company.com,145000,2020-03-15
2,Bob Martinez,Engineering,Tech Lead,bob@company.com,165000,2019-07-01
3,Charlie Kim,Data Science,Data Scientist,charlie@company.com,140000,2021-01-10
4,Diana Patel,Engineering,Staff Engineer,diana@company.com,180000,2018-11-20
5,Eve Johnson,Product,Product Manager,eve@company.com,155000,2020-08-05
EOF

cat > "$CORPUS/data/benchmarks.json" << 'EOF'
{
    "benchmark_suite": "SearchEnginePerformance",
    "environment": { "cpu": "AMD EPYC 7763", "memory": "256GB DDR4" },
    "results": {
        "indexing": { "documents_per_second": 52340, "total_documents": 10000000 },
        "search": { "single_term_latency_ms": 0.8, "concurrent_qps": 15000 }
    }
}
EOF

cd "$WORKDIR"

echo ""
echo -e "${B}╔════════════════════════════════════════════════════════════════╗${RST}"
echo -e "${B}║          FASTSEARCH COMPREHENSIVE VALIDATION SUITE           ║${RST}"
echo -e "${B}╚════════════════════════════════════════════════════════════════╝${RST}"
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[1/10] INDEXING VALIDATION${RST}"
# ══════════════════════════════════════════════════════════════

OUT=$("$BIN" index "$CORPUS" 2>&1)
assert_contains "Indexes all 13 files" "$OUT" "Indexed 13 files"
assert_contains "Reports unique terms"  "$OUT" "unique terms"
assert_contains "Saves index file"      "$OUT" "Index saved"
assert_true     "Index file exists and is non-empty" '[ -s ".fastsearch.idx" ]'
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[2/10] STATS VALIDATION${RST}"
# ══════════════════════════════════════════════════════════════

OUT=$("$BIN" stats 2>&1)
assert_contains "Stats: file count"  "$OUT" "Files indexed:.*13"
assert_contains "Stats: term count"  "$OUT" "Unique terms"
assert_contains "Stats: hash load"   "$OUT" "Hash map load"
assert_contains "Stats: data size"   "$OUT" "Total data size"
assert_contains "Stats: index size"  "$OUT" "Index file size"
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[3/10] SINGLE KEYWORD SEARCH — CORRECTNESS${RST}"
# ══════════════════════════════════════════════════════════════

OUT=$("$BIN" search database 2>&1)
assert_contains "'database' → error.log"         "$OUT" "error.log"
assert_contains "'database' → access.log"         "$OUT" "access.log"
assert_contains "'database' → database.yaml"      "$OUT" "database.yaml"
assert_contains "'database' → architecture.md"    "$OUT" "architecture.md"
assert_contains "'database' → meeting_notes.txt"  "$OUT" "meeting_notes.txt"
assert_contains "'database' finds 5 files"        "$OUT" "Found in 5 file"

OUT=$("$BIN" search hashmap 2>&1)
assert_contains "'hashmap' → hashtable.c"       "$OUT" "hashtable.c"
assert_contains "'hashmap' finds 1 file"        "$OUT" "Found in 1 file"
assert_not_contains "'hashmap' ✗ meeting_notes" "$OUT" "meeting_notes"

OUT=$("$BIN" search salary 2>&1)
assert_contains "'salary' → employees.csv" "$OUT" "employees.csv"
assert_contains "'salary' finds 1 file"    "$OUT" "Found in 1 file"
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[4/10] MULTI-KEYWORD AND SEARCH — RANKING${RST}"
# ══════════════════════════════════════════════════════════════

OUT=$("$BIN" search kubernetes docker deployment 2>&1)
assert_contains "k8s+docker+deploy → architecture.md" "$OUT" "architecture.md"
assert_contains "architecture.md matches 3/3"          "$OUT" "3/3"

OUT=$("$BIN" search alice budget 2>&1)
assert_contains "alice+budget → meeting_notes"    "$OUT" "meeting_notes"
FIRST=$(echo "$OUT" | grep "#1" | head -1)
assert_contains "alice+budget #1 is meeting_notes" "$FIRST" "meeting_notes"

OUT=$("$BIN" search ssl certificate expiration 2>&1)
FIRST=$(echo "$OUT" | grep "#1" | head -1)
assert_contains "ssl+cert+exp #1 is error.log" "$FIRST" "error.log"
assert_contains "error.log matches 3/3"         "$OUT"   "3/3"
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[5/10] CONTEXT LINES${RST}"
# ══════════════════════════════════════════════════════════════

OUT=$("$BIN" search database 2>&1)
assert_count_gte "Line numbers present (L##│)" "$OUT" "L[0-9]" 3

OUT=$("$BIN" search alice budget 2>&1)
assert_contains "Shows 'Prepare detailed' line" "$OUT" "Prepare detailed"
assert_contains "Shows attendees line"          "$OUT" "Attendees"

OUT=$("$BIN" search hashmap 2>&1)
assert_contains "Shows C source code" "$OUT" "typedef struct"
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[6/10] KEYWORD HIGHLIGHTING (ANSI RED)${RST}"
# ══════════════════════════════════════════════════════════════

OUT=$("$BIN" search database 2>&1)
assert_true "'database' highlighted red" \
    'echo "$OUT" | grep "${ESC}\[1;31m[Dd]atabase${ESC}\[0m" >/dev/null 2>&1'

OUT=$("$BIN" search alice 2>&1)
assert_true "'Alice' highlighted red" \
    'echo "$OUT" | grep "${ESC}\[1;31m[Aa]lice${ESC}\[0m" >/dev/null 2>&1'

OUT=$("$BIN" search kubernetes docker 2>&1)
TOTAL=$((TOTAL+1))
HAS_K=$(echo "$OUT" | grep -c "${ESC}\[1;31m[Kk]ubernetes${ESC}\[0m" || true)
HAS_D=$(echo "$OUT" | grep -c "${ESC}\[1;31m[Dd]ocker${ESC}\[0m" || true)
if [ "$HAS_K" -ge 1 ] && [ "$HAS_D" -ge 1 ]; then
    PASS=$((PASS+1)); printf "  ${G}✓${RST} Both keywords highlighted in multi-search\n"
else
    FAIL=$((FAIL+1)); printf "  ${R}✗${RST} Multi-keyword highlight incomplete (k:%d d:%d)\n" "$HAS_K" "$HAS_D"
fi

OUT=$("$BIN" search database 2>&1)
assert_true "File paths in cyan" \
    'echo "$OUT" | grep "${ESC}\[0;36m" >/dev/null 2>&1'
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[7/10] CASE INSENSITIVITY${RST}"
# ══════════════════════════════════════════════════════════════

R1=$("$BIN" search DATABASE    2>&1 | grep "Found in")
R2=$("$BIN" search database    2>&1 | grep "Found in")
R3=$("$BIN" search DataBase    2>&1 | grep "Found in")
assert_true "DATABASE = database = DataBase" '[ "$R1" = "$R2" ] && [ "$R2" = "$R3" ]'

R1=$("$BIN" search LATENCY 2>&1 | grep "Found in")
R2=$("$BIN" search latency 2>&1 | grep "Found in")
assert_true "LATENCY = latency" '[ "$R1" = "$R2" ]'
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[8/10] NOT FOUND / EDGE CASES${RST}"
# ══════════════════════════════════════════════════════════════

OUT=$("$BIN" search quantum blockchain 2>&1)
assert_contains "'quantum' reports not found" "$OUT" "not found"
assert_contains "No results message"          "$OUT" "No results found"

OUT=$("$BIN" search a 2>&1)
assert_contains "Single char 'a' skipped" "$OUT" "not found"

OUT=$("$BIN" 2>&1 || true)
assert_contains "No args → usage" "$OUT" "Usage"

OUT=$(cd /tmp && "$BIN" search test 2>&1 || true)
assert_contains "No index → error" "$OUT" "No index found"
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[9/10] CROSS-FORMAT FILE TYPE COVERAGE${RST}"
# ══════════════════════════════════════════════════════════════

OUT=$("$BIN" search search 2>&1)
assert_contains "Finds .py"   "$OUT" "search_engine.py"
assert_contains "Finds .md"   "$OUT" "api_reference.md"
assert_contains "Finds .log"  "$OUT" "access.log"
assert_contains "Finds .conf" "$OUT" "nginx.conf"
assert_contains "Finds .json" "$OUT" "benchmarks.json"
assert_contains "Finds .js"   "$OUT" "dashboard.js"

OUT=$("$BIN" search redis 2>&1)
assert_contains "Finds .yaml" "$OUT" "database.yaml"

OUT=$("$BIN" search salary 2>&1)
assert_contains "Finds .csv" "$OUT" "employees.csv"

OUT=$("$BIN" search hashmap 2>&1)
assert_contains "Finds .c" "$OUT" "hashtable.c"
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[10/10] PERFORMANCE & STRESS TEST (500 FILES)${RST}"
# ══════════════════════════════════════════════════════════════

STRESS="$WORKDIR/stresstest"
mkdir -p "$STRESS"
python3 -c "
import random
words = ['algorithm','database','network','protocol','encryption','server','client',
         'performance','optimization','latency','throughput','bandwidth','memory',
         'cache','index','query','search','filter','kubernetes','docker','deployment',
         'machine','learning','neural','training','model','redis','postgresql','kafka',
         'quantum','blockchain','cryptography','hashing','compression','encoding',
         'monitor','logging','tracing','metrics','dashboard','alert','incident']
exts = ['.txt','.md','.py','.c','.log','.json','.yaml','.html','.csv','.sh']
for i in range(500):
    ext = random.choice(exts)
    n = random.randint(100, 800)
    content = ' '.join(random.choice(words) for _ in range(n))
    lines = [content[j:j+random.randint(60,120)] for j in range(0, len(content), 80)]
    with open(f'$STRESS/file_{i:04d}{ext}', 'w') as f:
        f.write('\n'.join(lines))
"

OUT=$("$BIN" index "$STRESS" 2>&1)
assert_contains "Indexes 500 files" "$OUT" "Indexed 500 files"

IDX_TIME=$(echo "$OUT" | grep -oE '[0-9.]+ ms' | head -1 | sed 's/ ms//')
assert_true "Indexing < 2000ms (was ${IDX_TIME}ms)" '[ "$(echo "$IDX_TIME < 2000" | bc)" -eq 1 ]'

OUT=$("$BIN" search algorithm database encryption 2>&1)
SEARCH_TIME=$(echo "$OUT" | grep -oE '[0-9.]+ ms' | tail -1 | sed 's/ ms//')
assert_true "3-keyword search < 50ms (was ${SEARCH_TIME}ms)" '[ "$(echo "$SEARCH_TIME < 50" | bc)" -eq 1 ]'

assert_count_gte "Context lines at scale" "$OUT" "L[0-9]" 5
echo ""

# ══════════════════════════════════════════════════════════════
echo -e "${Y}[BONUS] INDEX PERSISTENCE${RST}"
# ══════════════════════════════════════════════════════════════

cd "$WORKDIR"
"$BIN" index "$CORPUS" > /dev/null 2>&1
R1=$("$BIN" search database 2>&1 | grep "Found in")
mv "$CORPUS" "${CORPUS}_bak"
R2=$("$BIN" search database 2>&1 | grep "Found in")
mv "${CORPUS}_bak" "$CORPUS"
assert_true "Search works from persisted index alone" '[ "$R1" = "$R2" ]'
echo ""

# ══════════════════════════════════════════════════════════════
# SUMMARY
# ══════════════════════════════════════════════════════════════
echo -e "${B}══════════════════════════════════════════════════════════════════${RST}"
if [ "$FAIL" -eq 0 ]; then
    echo -e "  ${G}✓ ALL $TOTAL TESTS PASSED ($PASS/$TOTAL)${RST}"
else
    echo -e "  ${R}✗ $FAIL FAILED${RST} / ${G}$PASS PASSED${RST} / $TOTAL TOTAL"
fi
echo -e "${B}══════════════════════════════════════════════════════════════════${RST}"
echo ""

exit "$FAIL"
