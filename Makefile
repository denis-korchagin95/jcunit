CC=gcc
SRC=./
BIN=./bin/
OBJ=./obj/
DEPENDENCIES_FILE=dependencies.mk
CFLAGS=-std=c89
LFLAGS=
INSTALL_PATH=/usr/local/bin/
TESTERS_PATH=testers/
BIN_TESTERS=$(BIN)$(TESTERS_PATH)
OBJ_TESTERS=$(OBJ)$(TESTERS_PATH)

DEVELOPMENT ?= 0

ifeq ($(DEVELOPMENT), 1)
	CFLAGS+=-g -Wall -O0
else
	CFLAGS+=-O3 -DNDEBUG
endif

TESTERS=tokenizer-tester tokenizer-special-mode-tester parser-tester compiler-tester diff-tester allocator-tester

PROGRAM=jcunit

SAMPLE_FILE=./examples/base.test

vpath %.c $(SRC)
vpath %.c $(HEADERS)

all: build

OBJECTS+=main.o
OBJECTS+=tokenizer.o
OBJECTS+=string.o
OBJECTS+=list.o
OBJECTS+=ast.o
OBJECTS+=parse.o
OBJECTS+=runner.o
OBJECTS+=child-process.o
OBJECTS+=show-result.o
OBJECTS+=util.o
OBJECTS+=fs.o
OBJECTS+=version.o
OBJECTS+=test-iterator.o
OBJECTS+=compiler.o
OBJECTS+=source.o
OBJECTS+=options.o
OBJECTS+=application.o
OBJECTS+=errors.o
OBJECTS+=allocator.o
OBJECTS+=diff.o
OBJECTS+=match.o
OBJECTS+=cache.o

ifeq ($(DEVELOPMENT), 1)
	OBJECTS+=print.o
endif

OBJECTS_TOKENIZER_TESTER=$(TESTERS_PATH)tokenizer-tester.o print.o tokenizer.o string.o util.o options.o errors.o allocator.o
OBJECTS_TOKENIZER_SPECIAL_MODE_TESTER=$(TESTERS_PATH)tokenizer-special-mode-tester.o print.o tokenizer.o \
string.o util.o options.o errors.o allocator.o
OBJECTS_PARSER_TESTER=$(TESTERS_PATH)parser-tester.o print.o tokenizer.o string.o util.o options.o parse.o \
ast.o list.o errors.o allocator.o
OBJECTS_COMPILER_TESTER=$(TESTERS_PATH)compiler-tester.o print.o tokenizer.o string.o util.o options.o \
parse.o ast.o list.o compiler.o errors.o application.o fs.o source.o show-result.o test-iterator.o runner.o \
child-process.o allocator.o diff.o match.o cache.o

build: $(addprefix $(OBJ), $(OBJECTS)) | dependencies
	$(CC) $(LFLAGS) $^ -o $(BIN)$(PROGRAM)

production: clean
	$(MAKE) DEVELOPMENT=0

tokenizer-tester: $(addprefix $(OBJ), $(OBJECTS_TOKENIZER_TESTER))
	$(CC) $(LFLAGS) $^ -o $(BIN_TESTERS)tokenizer-tester

tokenizer-special-mode-tester: $(addprefix $(OBJ), $(OBJECTS_TOKENIZER_SPECIAL_MODE_TESTER))
	$(CC) $(LFLAGS) $^ -o $(BIN_TESTERS)tokenizer-special-mode-tester

parser-tester: $(addprefix $(OBJ), $(OBJECTS_PARSER_TESTER))
	$(CC) $(LFLAGS) $^ -o $(BIN_TESTERS)parser-tester

compiler-tester: $(addprefix $(OBJ), $(OBJECTS_COMPILER_TESTER))
	$(CC) $(LFLAGS) $^ -o $(BIN_TESTERS)compiler-tester

OBJECTS_DIFF_TESTER=$(TESTERS_PATH)diff-tester.o diff.o match.o string.o allocator.o errors.o util.o

diff-tester: $(addprefix $(OBJ), $(OBJECTS_DIFF_TESTER))
	$(CC) $(LFLAGS) $^ -o $(BIN_TESTERS)diff-tester

OBJECTS_ALLOCATOR_TESTER=$(TESTERS_PATH)allocator-tester.o allocator.o errors.o util.o

allocator-tester: $(addprefix $(OBJ), $(OBJECTS_ALLOCATOR_TESTER))
	$(CC) $(LFLAGS) $^ -o $(BIN_TESTERS)allocator-tester

dependencies:
	@rm -rf $(DEPENDENCIES_FILE)
	@$(foreach file, $(OBJECTS), $(CC) -MT $(OBJ)$(file) -MM $(patsubst %.o, %.c, $(file)) >> $(DEPENDENCIES_FILE);)

test:
	$(BIN)$(PROGRAM) --colors tests/

smoke:
	./$(TESTERS_PATH)smoke.sh $(BIN)$(PROGRAM)

check: smoke test

rebuild: clean build build-testers

test-clean: rebuild test

build-testers: $(TESTERS)

install: production
	cp $(BIN)$(PROGRAM) $(INSTALL_PATH)$(PROGRAM)

uninstall:
	rm -rfv $(INSTALL_PATH)$(PROGRAM)

clean:
	rm -rfv $(BIN)$(PROGRAM)
	rm -rfv $(OBJ)*.o
	rm -rfv $(OBJ_TESTERS)*.o
	rm -rfv $(BIN_TESTERS)*

$(OBJ)%.o: %.c
	$(CC) $(CFLAGS) -c $(SRC)$*.c -o $@

-include $(DEPENDENCIES_FILE)
