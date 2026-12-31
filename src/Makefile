CXX = g++

DFSIM_DIR   = ../src
INC_DIR     = /usr/include
INC_INSTALL = /usr/include/dfsimulatorc++
LIB_INSTALL = /usr/lib
LIB         = libDFSimulatorC++.so

SOURCES = MathTypes.cpp Integrators.cpp FVM1D.cpp \
          MechanicsGravity.cpp WavesAcoustics.cpp ThermoKineticEntropy.cpp \
	  FluidNavierStokes.cpp GasMedium.cpp MultiphysicsCoupling.cpp \
	  RigidBodyWorld.cpp FiniteElementSolver.cpp FiniteVolumeGrid.cpp \
	  TankBallistics.cpp

OBJS = $(addsuffix .o, $(basename $(notdir $(SOURCES))))
DEPS = $(OBJS:.o=.d)
UNAME_S := $(shell uname -s)

OPT_FLAGS = -O3
ifeq ($(SANITIZE), 1)
	OPT_FLAGS = -O1 -g -fsanitize=address -fno-omit-frame-pointer
endif

CXXFLAGS = -std=c++17 $(OPT_FLAGS) -fPIC -I$(DFSIM_DIR) -I$(INC_DIR) -Wall -Wextra -Wformat -MMD -MP
LDFLAGS  = -shared
LDLIBS   = -lm

ifeq ($(UNAME_S), Linux)
	ECHO_MESSAGE = "DFSimulatorC++ v1.0 from GFreya OS / Linux"
	CXXFLAGS += -fopenmp
	LDFLAGS  += -fopenmp
	LDLIBS   += -ldl
endif

ifeq ($(UNAME_S), Darwin)
	ECHO_MESSAGE = "DFSimulatorC++ v1.0 for macOS"
	LIB         = libDFSimulatorC++.dylib
	INC_INSTALL = /usr/local/include/dfsimulatorc++
	LIB_INSTALL = /usr/lib
	LDFLAGS     = -dynamiclib
	ifneq (,$(findstring g++,$(CXX)))
		CXXFLAGS += -fopenmp
		LDFLAGS  += -fopenmp
	endif
endif

ifeq ($(SANITIZE), 1)
	LDFLAGS += -fsanitize=address
endif

##---------------------------------------------------------------------
## BUILD RULES
##---------------------------------------------------------------------

.PHONY: all install uninstall clean

all: $(LIB)
	@echo Build complete for $(ECHO_MESSAGE)

%.o: $(DFSIM_DIR)/%.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(LIB): $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $^ $(LDLIBS)

install: $(LIB)
	mkdir -p $(INC_INSTALL) $(LIB_INSTALL)
	cp $(DFSIM_DIR)/*.h $(INC_INSTALL)/
	cp $(LIB) $(LIB_INSTALL)/
	ldconfig 2>/dev/null || true

uninstall:
	rm -rf $(INC_INSTALL)
	rm -f $(LIB_INSTALL)/$(LIB)
	ldconfig 2>/dev/null || true

-include $(DEPS)

clean:
	rm -f $(OBJS) $(DEPS) $(LIB)
