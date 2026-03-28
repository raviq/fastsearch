<p align="center">
  <img src="fastsearch_icon.svg" width="400" alt="fastsearch logo"/>
</p>

# FastSearch

Local file indexer and search engine. Indexes entire directory trees and search across thousands of files with ranked results, context previews, and highlighted keywords.

```
$ ./fastsearch search database migration

  Found in 3 file(s):

  Rank  Match   Score   Size      File
  ----  -----   -----   --------  ----
  #1    2/2    5       772B      logs/error.log
         L1   │ 2024-11-15 CRITICAL [database] PostgreSQL connection refused
         L3   │ WARN [failover] Initiating failover to replica database
         L6   │ INFO [database] Primary database recovered

  #2    2/2    3       755B      docs/meeting_notes.txt
         L11  │ - Database migration could cause temporary performance degradation

  #3    1/2    1       1.0KB     docs/architecture.md
         L5   │ Each service maintains its own database and communicates through Kafka

  Search completed in 1.274 ms
```
*(Keywords are highlighted in red in your terminal)*

---

## Features

- **Inverted index** with FNV-1a hash map — O(1) term lookups
- **Memory-mapped I/O** (`mmap` + `MADV_SEQUENTIAL`) — zero-copy file reading
- **50+ file types** — source code, config, logs, data, markup, and PDF
- **Multi-keyword AND search** — results ranked by match count, then term frequency
- **Context preview** — shows matching lines with line numbers
- **Red keyword highlighting** — ANSI color output in any modern terminal
- **Persistent binary index** — index once, search instantly on reload
- **Case-insensitive** — `DATABASE`, `database`, and `DataBase` all match
- **Interactive REPL** — continuous search session with timing
- **PDF support** — extracts text via `pdftotext` (optional dependency)

## Performance

| Metric | Result |
|---|---|
| Index 500 files (2.2 MB) | ~160 ms |
| Index 1000 files (2.7 MB) | ~270 ms |
| Single keyword search | < 1 ms |
| Multi-keyword search (3 terms) | ~1–4 ms |
| Index persistence (save/load) | < 500 ms |

---

## Quick Start

### Build

```bash
make
```

Or manually:

```bash
gcc -O3 -march=native -o fastsearch fastsearch.c -lrt
```

### Index a directory

```bash
./fastsearch index ~/projects/mycode
```

This recursively scans the directory, tokenizes all supported files, builds an inverted index, and saves it to `.fastsearch.idx` in the current working directory.

### Search

```bash
# Single keyword
./fastsearch search authentication

# Multiple keywords (AND search — files matching more terms rank higher)
./fastsearch search kubernetes docker deployment

# Interactive mode — continuous search session
./fastsearch interactive
```

### Other commands

```bash
# Show index statistics
./fastsearch stats

# View help
./fastsearch help
```

---

## Supported File Types

| Category | Extensions |
|---|---|
| **C/C++** | `.c` `.h` `.cpp` `.cc` `.cxx` `.hpp` |
| **Python** | `.py` |
| **JavaScript/TypeScript** | `.js` `.ts` `.jsx` `.tsx` |
| **Web** | `.html` `.htm` `.css` |
| **Data** | `.json` `.xml` `.yaml` `.yml` `.toml` `.csv` `.tsv` |
| **Docs/Markup** | `.md` `.markdown` `.txt` `.rst` `.org` `.tex` `.bib` |
| **Config** | `.cfg` `.ini` `.conf` `.env` `.gitignore` |
| **Shell** | `.sh` `.bash` `.zsh` `.fish` |
| **Other Languages** | `.java` `.rs` `.go` `.rb` `.php` `.pl` `.lua` `.r` `.m` `.swift` `.kt` `.scala` `.sql` |
| **Build** | `Makefile` `Dockerfile` `.cmake` |
| **Logs** | `.log` |
| **PDF** | `.pdf` (requires `pdftotext`) |

Directories like `node_modules`, `__pycache__`, `.git`, `vendor`, `build`, and `dist` are automatically skipped.

---

## How It Works

### Indexing Phase

1. **Recursive traversal** — walks the directory tree, skipping hidden files and known junk directories
2. **File type detection** — matches by extension (50+ text formats) or known filename (`Makefile`, `Dockerfile`, etc.)
3. **Memory-mapped reading** — uses `mmap()` with `MADV_SEQUENTIAL` for zero-copy, kernel-optimized sequential reads
4. **Tokenization** — splits content into alphanumeric tokens (minimum 2 characters), lowercased
5. **Index construction** — inserts each (term → file, count) pair into an open-addressing hash map using FNV-1a hashing
6. **Persistence** — writes a compact binary index file (`.fastsearch.idx`) for instant reload

### Search Phase

1. **Index load** — reads the binary index file into memory
2. **Term lookup** — O(1) hash map lookup for each query term
3. **Result merging** — combines posting lists across terms, counting matches per file
4. **Ranking** — sorts by (terms_matched DESC, total_frequency DESC)
5. **Context extraction** — opens top result files, scans for matching lines, highlights keywords with ANSI escape codes

---

## Installation

### Prerequisites

- **GCC** (or any C99 compiler)
- **Linux** (uses `mmap`, `madvise`, `clock_gettime`)
- **make** (optional, for the Makefile)
- **pdftotext** (optional, for PDF support)

### Install dependencies

```bash
# Debian/Ubuntu
sudo apt install build-essential poppler-utils

# Fedora/RHEL
sudo dnf install gcc make poppler-utils

# Arch
sudo pacman -S base-devel poppler

# macOS (Homebrew) — requires minor portability adjustments
brew install poppler
```

### Build & Install

```bash
# Build
make

# Install system-wide (optional)
sudo make install

# Uninstall
sudo make uninstall
```

---

## Configuration

FastSearch uses compile-time constants that can be tuned in `fastsearch.c`:

| Constant | Default | Description |
|---|---|---|
| `MAX_FILES` | 100,000 | Maximum files in one index |
| `HASH_MAP_SIZE` | 1,048,576 | Hash map buckets (~1M) |
| `MAX_POSTINGS` | 64 | Max files stored per term |
| `MAX_TOKEN_LEN` | 256 | Max characters per token |
| `MAX_CONTEXT_LINES` | 3 | Matching lines shown per result |
| `INDEX_FILE` | `.fastsearch.idx` | Index filename |

For very large corpora (millions of files), increase `MAX_FILES` and `HASH_MAP_SIZE`.

---

## Project Structure

```
fastsearch/
├── fastsearch.c        # Complete source (single-file, no dependencies)
├── Makefile            # Build, install, test, clean
├── README.md           # This file
├── LICENSE             # MIT License
├── .gitignore          # Git ignore rules
└── test/
    └── run_tests.sh    # Automated test suite (55 tests)
```

---

## Testing

```bash
# Run the full test suite (55 tests across 11 categories)
make test
```

The test suite validates the indexing, stats, single and multi-keyword search correctness, result ranking, context lines, ANSI highlighting, case insensitivity, edge cases, cross-format file types, performance under stress (500 files), and index persistence.

---

## License

Distributed under the GNU General Public License v3.0. See [LICENSE](LICENSE) for details.

© 2026 [Rafik Hadfi](mailto:rafik.hadfi@gmail.com)
