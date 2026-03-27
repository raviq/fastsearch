# FastSearch — Build & Run

## Prerequisites

```bash
# Debian/Ubuntu
sudo apt install build-essential

# Optional: PDF support
sudo apt install poppler-utils
```

## Build

```bash
make
```

## Run

```bash
# 1. Index a folder (creates .fastsearch.idx in current directory)
./fastsearch index /path/to/your/folder

# 2. Search
./fastsearch search keyword
./fastsearch search multiple keywords here

# 3. Interactive mode (continuous search session)
./fastsearch interactive

# 4. View index stats
./fastsearch stats
```

## Example Session

```bash
$ make
$ ./fastsearch index ~/projects/myapp
Indexed 342 files, 8471 unique terms in 89.2 ms
Index saved to '.fastsearch.idx' (186.4 KB) in 12.1 ms

$ ./fastsearch search authentication token
  Found in 8 file(s) (showing files matching 2/2 terms first):

  #1    2/2    12      4.2KB     src/auth/middleware.py
         L23  │ def verify_authentication(request, token):
         L45  │ raise AuthError("Invalid token for authentication")

  #2    2/2    7       2.1KB     config/security.yaml
         L8   │ authentication:
         L12  │   token_expiry: 3600

  Search completed in 1.274 ms
```

## Other Make Targets

```bash
make debug       # Build with AddressSanitizer (for development)
make test        # Run 55 automated tests
make install     # Install to /usr/local/bin
make uninstall   # Remove from /usr/local/bin
make clean       # Remove build artifacts
```
