CXX      := g++
CC       := gcc
CXXFLAGS := -std=c++17 -O3 -Wall -Wextra
CFLAGS   := -O3
LDFLAGS  :=
TARGET   := dfsimulatorC++
OBJ_DIR  := obj

ifeq ($(SANITIZE), 1)
    CXXFLAGS := -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address -fno-omit-frame-pointer
    CFLAGS   := -O1 -g -fsanitize=address -fno-omit-frame-pointer
    LDFLAGS  += -fsanitize=address
endif

COMMON_DIR := ../common
GLAD_DIR   := $(COMMON_DIR)/glad

INCLUDES   := -I. -I$(COMMON_DIR) -I$(GLAD_DIR) -I/usr/include/dfsimulatorc++
LIBS       := -lDFSimulatorC++ -limgui -limplot -lglfw -lGL -ldl -lpthread

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S), Linux)
    INCLUDES += $(shell pkg-config --cflags gtk+-3.0)
    LIBS     += $(shell pkg-config --libs gtk+-3.0)
endif
ifeq ($(UNAME_S), Darwin)
    LIBS := -lDFSimulatorC++ -limgui -limplot -lglfw -framework OpenGL -framework Cocoa -framework IOKit -framework CoreVideo
    CXXFLAGS += -D__APPLE__
endif

SOURCES := Visualization.cpp \
           $(COMMON_DIR)/AppHost.cpp \
           $(COMMON_DIR)/Camera.cpp \
           $(COMMON_DIR)/Renderer.cpp

OBJECTS := $(patsubst %.cpp, $(OBJ_DIR)/%.o, $(notdir $(SOURCES))) $(OBJ_DIR)/glad.o

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CXX) $(LDFLAGS) $(OBJECTS) -o $@ $(LIBS)

$(OBJ_DIR)/%.o: %.cpp
	@mkdir -p $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/%.o: $(COMMON_DIR)/%.cpp
	@mkdir -p $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/glad.o: $(GLAD_DIR)/glad.c
	@mkdir -p $(OBJ_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

clean:
	rm -rf $(OBJ_DIR) $(TARGET)

.PHONY: all clean
