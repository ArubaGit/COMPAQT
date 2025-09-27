# Compiler
CC = g++


# Source files
SRC = Main.cpp  ../../picoquic/loglib/autoqlog.c  ../../picoquic/picoquic/sender.c
# SRC = QuicMinRttS.cpp  ../../picoquic/loglib/autoqlog.c  ../../picoquic/picoquic/sender.c
# SRC = QuicMinRttTileLevelS.cpp  ../../picoquic/loglib/autoqlog.c  ../../picoquic/picoquic/sender.c

# Output binary
# PROJECT = MinRttServer
PROJECT = Server
# PROJECT = MinRttServerTileLevel


# Include paths (for header files)
INCLUDE_PATHS = -I. \
				-I../../picoquic/picoquic \
				-I../../picoquic/loglib 

# Library paths (where the linker looks for libraries)
LIB_PATHS = -L../../picoquic/_deps/picotls-build \
			-L../../picoquic \
			-L/lib/x86_64-linux-gnu \
            -L/usr/lib

# Libraries to link against
LIBRARIES = -lpicoquic-core \
            -lpicoquic-log \
            -lpicotls-core \
            -lpicotls-fusion \
            -lpicotls-minicrypto \
            -lpicotls-openssl \
            -lssl \
            -lcrypto \
			-lpthread \
			`pkg-config --cflags --libs opencv4` \
			-lX11

CFLAGS = -g -Og -pg -fpermissive -std=gnu++17 -O2 $(INCLUDE_PATHS)

# Linker flags
LDFLAGS = $(LIB_PATHS) $(LIBRARIES)


$(PROJECT) : $(SRC)
	$(CC) $(CFLAGS) $(SRC) $(LDFLAGS) -o $(PROJECT) 

# Clean up the built binary
clean:
	rm -f $(PROJECT)