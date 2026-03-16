PROJECT_NAME := DcisML

CXX := g++
AR := ar
CXXSTD := -std=c++17

PLATFORM ?= win32
VULKAN_SDK ?= G:/LowLevel/Vulkan-1.4.328.1

SRC_DIR := src
INC_DIR := include
BUILD_DIR := build
LIB_DIR := lib

TARGET := $(LIB_DIR)/lib$(PROJECT_NAME).a

CXXFLAGS := $(CXXSTD) -Wall -Wextra -I$(INC_DIR)
ARFLAGS := rcs

SRC_FILES :=
ifeq ($(PLATFORM),win32)
    SRC_FILES += $(SRC_DIR)/window_win32.cpp
    CXXFLAGS += -D_WIN32 -DVK_USE_PLATFORM_WIN32_KHR -I$(VULKAN_SDK)/Include
endif

ifeq ($(PLATFORM),x11)
    SRC_FILES += $(SRC_DIR)/window_x11.cpp
endif

OBJ_FILES := $(SRC_FILES:$(SRC_DIR)/%.cpp=$(BUILD_DIR)/%.o)
DEP_FILES := $(OBJ_FILES:.o=.d)

all: $(TARGET)

$(TARGET): $(OBJ_FILES)
	@if not exist "$(LIB_DIR)" mkdir "$(LIB_DIR)"
	$(AR) $(ARFLAGS) $@ $(OBJ_FILES)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.cpp
	@if not exist "$(dir $@)" mkdir "$(dir $@)"
	$(CXX) $(CXXFLAGS) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

clean:
	@if exist "$(BUILD_DIR)" rmdir /s /q "$(BUILD_DIR)"
	@if exist "$(LIB_DIR)" rmdir /s /q "$(LIB_DIR)"

-include $(DEP_FILES)

.PHONY: all clean
