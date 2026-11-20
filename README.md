# see89

Search wiby.me and DuckDuckGo (html version) from the terminal. Written in C89. Needs `curl` or `wget` at runtime.

## Build

    cc -std=c89 -pedantic -O2 -o see89 see89.c
    sudo cp see89 /usr/local/bin/

Uses POSIX `popen` to call curl/wget (C89 itself has no networking).

## Usage

    see89 "query"                 # both engines
    see89 --wiby "query"          # wiby.me only
    see89 --duck "query"          # DuckDuckGo only
    see89 -n 5 --duck "query"     # 5 results per engine
    see89 --urls "query"          # bare URLs, one per line

## Output

Title, then URL, per result. Results are deduplicated by URL. DuckDuckGo ads are skipped.
Exit code 1 if nothing was found.

## Notes

- Parsing is string-based; if wiby or DDG change their HTML, it breaks.
