# Builds the gavel-lang kernel (the ratify-lang a46d5df and 71f2c22 kernel,
# a port of permit-lang 3d47120 and 18deea2) on the tcc-wasm host with
# TinyCC. See README.md. src/front/lower.c, src/wasm.c and src/ir.h are in
# the build from S3.
TCC ?= tcc
CC ?= cc
CFLAGS = -std=c99 -Wall -Werror -Isrc
CLANG_FLAGS = -std=c99 -Wall -Wextra -Wswitch-enum -Werror -fsyntax-only -Isrc
FRONT = src/front/base.c src/front/codes.c src/front/plantab.c src/front/lexer.c src/front/parser.c src/front/fmt.c src/front/front.c src/front/eval.c src/front/check.c src/front/lower.c
TARGET = src/wasm.c
# The JSON layer (S11, Q-S11-2 (a)): a port of ratify-lang 08cfe5d
# (a copy of permit-lang). src/front/report.c writes the report lines.
JSON = src/jsonout.c host/jsonin.c host/jcs.c
B64 = src/b64.c
X402 = src/x402.c
SERVE = src/serve.c
REPORT = src/front/report.c src/front/checkjson.c src/front/noir.c src/front/tfhe.c src/front/bristol.c $(JSON)
SRC = src/main.c src/mcp.c $(B64) $(X402) $(SERVE) $(FRONT) $(TARGET) $(REPORT)
FRONT_TOOL = test/fronttool.c $(filter-out src/front/front.c src/front/lower.c,$(FRONT))
PATH_TOOL = test/pathtool.c $(filter-out src/front/front.c src/front/lower.c,$(FRONT))
NOTRAP_TOOL = test/notraptool.c
# The engine (S10 U1): the ratify-lang 08cfe5d host engine. langc does not link it.
ENGINE_TOOL = test/enginetool.c host/engine.c host/wasmread.c
# gaveld (S10 U2): the T1 host in replay mode, on the same engine.
GAVELD = host/gaveld.c host/wrk_common.c host/wrk_net.c host/engine.c host/wasmread.c
REPORT_TOOL = test/reporttool.c
# The langc mcp row and write-error checks (S17).
MCP_TOOL = test/mcptool.c
# The langc serve offline stub facilitator and check runner (S18).
X402_STUB = test/x402stub.c host/jsonin.c src/front/base.c src/crypto/keccak.c
SERVE_TOOL = test/servetool.c $(SERVE) src/mcp.c $(B64) $(X402) $(JSON) src/front/base.c src/crypto/keccak.c
# The S19 discovery and funding metadata verifier (Q-S19-4 (a)).
META_TOOL = test/metatool.c $(B64) $(X402) $(JSON) src/front/base.c
# The S20 agent skill verifier (Q-S20-1 (a)).
SKILL_TOOL = test/skilltool.c
JSON_TOOL = test/jsontool.c $(JSON) src/front/base.c
TFHE_TOOL = test/tfhetool.c $(JSON) src/front/base.c
BRISTOL_TOOL = test/bristoltool.c src/front/base.c
WRK_TOOL = test/wrktool.c host/wrk_common.c host/engine.c host/wasmread.c
MEMBER_TOOL = test/membertool.c host/wrk_common.c host/engine.c host/wasmread.c
# The crypto layer (S8): the C oracle of test/cryptotool.c. langc does not
# link it; only build/cryptotool does.
CRYPTO = src/crypto/u256.c src/crypto/bn254.c src/crypto/keccak.c src/crypto/poseidon.c
CRYPTO_TOOL = test/cryptotool.c $(CRYPTO)
HEADERS = $(wildcard src/*.h src/front/*.h src/crypto/*.h host/*.h)

.PHONY: build check check-clang check-member-full check-testnet clean

build: build/langc build/fronttool build/pathtool build/notraptool build/cryptotool build/enginetool build/gaveld build/reporttool build/jsontool build/tfhetool build/bristoltool build/wrktool build/membertool build/mcptool build/x402stub build/servetool build/metatool build/skilltool

build/domain.c: domain/domain.lang gen/embed.c
	mkdir -p build
	$(TCC) -run gen/embed.c domain/domain.lang build/domain.c

build/langc: $(SRC) $(HEADERS) build/domain.c
	$(TCC) $(CFLAGS) -Ihost -o build/langc $(SRC) build/domain.c

build/fronttool: $(FRONT_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/fronttool $(FRONT_TOOL)

build/pathtool: $(PATH_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/pathtool $(PATH_TOOL)

build/notraptool: $(NOTRAP_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/notraptool $(NOTRAP_TOOL)

build/cryptotool: $(CRYPTO_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/cryptotool $(CRYPTO_TOOL)

build/enginetool: $(ENGINE_TOOL) $(HEADERS)
	mkdir -p build
	$(CC) -std=c99 -O2 -Wall -Werror -Isrc -Ihost -o build/enginetool $(ENGINE_TOOL)

build/gaveld: $(GAVELD) $(HEADERS)
	mkdir -p build
	$(CC) -std=c99 -O2 -Wall -Werror -Isrc -Ihost -o build/gaveld $(GAVELD)

build/reporttool: $(REPORT_TOOL)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/reporttool $(REPORT_TOOL)

build/jsontool: $(JSON_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ihost -o build/jsontool $(JSON_TOOL)

build/tfhetool: $(TFHE_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ihost -o build/tfhetool $(TFHE_TOOL)

build/bristoltool: $(BRISTOL_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/bristoltool $(BRISTOL_TOOL)

build/wrktool: $(WRK_TOOL) $(HEADERS)
	mkdir -p build
	$(CC) -std=c99 -O2 -Wall -Werror -Isrc -Ihost -o build/wrktool $(WRK_TOOL)

build/membertool: $(MEMBER_TOOL) $(HEADERS)
	mkdir -p build
	$(CC) -std=c99 -O2 -Wall -Werror -Isrc -Ihost -o build/membertool $(MEMBER_TOOL)

build/mcptool: $(MCP_TOOL)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/mcptool $(MCP_TOOL)

build/x402stub: $(X402_STUB) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ihost -o build/x402stub $(X402_STUB)

build/servetool: $(SERVE_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ihost -o build/servetool $(SERVE_TOOL)

build/metatool: $(META_TOOL) $(HEADERS)
	mkdir -p build
	$(TCC) $(CFLAGS) -Ihost -o build/metatool $(META_TOOL)

build/skilltool: $(SKILL_TOOL)
	mkdir -p build
	$(TCC) $(CFLAGS) -o build/skilltool $(SKILL_TOOL)

check-clang: build/domain.c
	$(CC) $(CLANG_FLAGS) -Ihost $(SRC) build/domain.c
	$(CC) $(CLANG_FLAGS) $(FRONT_TOOL)
	$(CC) $(CLANG_FLAGS) $(PATH_TOOL)
	$(CC) $(CLANG_FLAGS) $(NOTRAP_TOOL)
	$(CC) $(CLANG_FLAGS) $(CRYPTO_TOOL)
	$(CC) $(CLANG_FLAGS) -Ihost $(ENGINE_TOOL)
	$(CC) $(CLANG_FLAGS) -Ihost $(GAVELD)
	$(CC) $(CLANG_FLAGS) $(REPORT_TOOL)
	$(CC) $(CLANG_FLAGS) -Ihost $(JSON_TOOL)
	$(CC) $(CLANG_FLAGS) -Ihost $(TFHE_TOOL)
	$(CC) $(CLANG_FLAGS) $(BRISTOL_TOOL)
	$(CC) $(CLANG_FLAGS) -Ihost $(WRK_TOOL)
	$(CC) $(CLANG_FLAGS) -Ihost $(MEMBER_TOOL)
	$(CC) $(CLANG_FLAGS) $(MCP_TOOL)
	$(CC) $(CLANG_FLAGS) -Ihost $(X402_STUB)
	$(CC) $(CLANG_FLAGS) -Ihost $(SERVE_TOOL)
	$(CC) $(CLANG_FLAGS) -Ihost $(META_TOOL)
	$(CC) $(CLANG_FLAGS) $(SKILL_TOOL)

check: build/langc build/fronttool build/pathtool build/notraptool build/cryptotool build/enginetool build/gaveld build/reporttool build/jsontool build/tfhetool build/bristoltool build/wrktool build/membertool build/mcptool build/x402stub build/servetool build/metatool build/skilltool check-clang
	sh test/gate.sh
	sh test/review.sh
	build/fronttool
	build/pathtool
	build/metatool --unit

check-member-full: build/langc build/gaveld build/wrktool build/membertool
	@tmp=$$(mktemp -d "$${TMPDIR:-/tmp}/gavel-member-full.XXXXXX") || exit 1; \
	trap 'rm -rf "$$tmp"' EXIT; \
	build/langc --kit build domain/wrk.lang -o "$$tmp/wrk.wasm" && \
	build/membertool "$$tmp/wrk.wasm" --full

# The base-sepolia row (S18b, Q-S18b-1..8 (a)). Needs 3 operator inputs
# (docs/SERVE.md). It is not a part of `make check`.
check-testnet: build/langc build/servetool
	build/servetool --testnet --count-log build/testnet-count.tsv

clean:
	rm -rf build
