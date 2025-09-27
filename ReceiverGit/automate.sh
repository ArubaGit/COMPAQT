#!/bin/bash

CLOCK_SCRIPT="/home/aurora/Documents/Thesis/Code/Receiver/new_clock_serv.py"
REC_DIR="/home/aurora/Documents/Thesis/Code/Receiver"

# Set the base directory and base name
OUTPUT_DIR="/home/aurora/Documents/Thesis/Code/Receiver/OutputFiles"
BASE_NAME="output"
EXT="txt"

# Find next available output filename
i=1
while [[ -f "$OUTPUT_DIR/${BASE_NAME}${i}.${EXT}" ]]; do
    ((i++))
done

OUTPUT_FILE="$OUTPUT_DIR/${BASE_NAME}${i}.${EXT}"
echo "[INFO] Using output file: $OUTPUT_FILE"
# 0. Sync time
echo "[INFO] Syncing time with NTP..."
sudo timedatectl set-ntp true && echo "[SUCCESS] Time synced."



echo "[INFO] Launching Client..."
gnome-terminal -- bash -c "cd \"$REC_DIR\" && ./MinRttReceiverTileLevel > \"$OUTPUT_FILE\" 2>&1; exec bash"

sleep 5

# 1. Launch clock GUI (no terminal)
echo "[INFO] Launching clock..."
python3 "$CLOCK_SCRIPT" &


echo "[INFO] Starting screen recording..."

# Directory where files should be saved
SAVE_DIR="/home/aurora/Documents/Thesis/Code/Receiver/Clock"
mkdir -p "$SAVE_DIR"  # Ensure directory exists

# Base name and extension
BASE_NAME="output"
EXT="mp4"
FILENAME="${BASE_NAME}.${EXT}"
FULL_PATH="${SAVE_DIR}/${FILENAME}"

i=1
# Loop to find a non-existing filename
while [ -f "$FULL_PATH" ]; do
    FILENAME="${BASE_NAME}${i}.${EXT}"
    FULL_PATH="${SAVE_DIR}/${FILENAME}"
    ((i++))
done

# Start ffmpeg with the chosen path
ffmpeg -video_size 200x140 -framerate 4 -f x11grab -i :0.0+48,90 -t 235 -r 4 "$FULL_PATH"

echo "[SUCCESS] Recording complete. Saved to $FULL_PATH"



