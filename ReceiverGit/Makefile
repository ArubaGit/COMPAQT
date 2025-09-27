# Compiler
CC = g++ -g

# Source files
SRC = Receiver.cpp  ../../picoquic/loglib/autoqlog.c 
# SRC = QuicMinrttR.cpp  ../../picoquic/loglib/autoqlog.c 
# SRC = QuicMinRttTileLevelR.cpp  ../../picoquic/loglib/autoqlog.c 

# Output binary
PROJECT = Receiver
# PROJECT = MinRttReceiver
# PROJECT = MinRttReceiverTileLevel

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

CFLAGS = -g -Og  -pg -std=gnu++17 $(INCLUDE_PATHS)

# Linker flags
LDFLAGS = $(LIB_PATHS) $(LIBRARIES)


$(PROJECT) : $(SRC)
	$(CC) $(CFLAGS) $(SRC) $(LDFLAGS) -o $(PROJECT) 

# Clean up the built binary
clean:
	rm -f $(PROJECT)
