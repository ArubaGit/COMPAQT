# !/bin/bash

## Set the video you want to play
#VIDEO="Video2.mp4"

# Set this to either "car", "bus", or "walk"
TRACE_TYPE="bus"

#outputfilename
BASE_NAME="output"

CLOCK_SCRIPT="/home/nrl/Desktop/Aruba/Code/Server/new_clock_serv.py"
SERVER_DIR="/home/nrl/Desktop/Aruba/Code/Server"

# Set the base directory and base name
OUTPUT_DIR="/home/nrl/Desktop/Aruba/Code/Server/outputFiles"
EXT="txt"

# Find next available output filename
i=1
while [[ -f "$OUTPUT_DIR/${BASE_NAME}${i}.${EXT}" ]]; do
    ((i++))
done

OUTPUT_FILE="$OUTPUT_DIR/${BASE_NAME}${i}.${EXT}"

echo "[INFO] Syncing time..."
sudo timedatectl set-ntp true

echo "[INFO] Starting server in a new terminal..."
gnome-terminal --title="Server" -- bash -c "cd \"$SERVER_DIR\" && ./MinRttServerTileLevel >  \"$OUTPUT_FILE\" 2>&1; exec bash"

# Wait for server to initialize and accept inputs
sleep 10

# echo "[INFO] Opening 4 SSH terminals with specific commands..."


# Directory containing the trace logs
TRACE_DIR="./mahimahi_with_scaling_20"

# Choose logs based on TRACE_TYPE
case "$TRACE_TYPE" in
  car)
    LOG1="report_car_0001.log"
    LOG2="report_car_0004.log"
    ;;
  bus)
    LOG1="report_bus_0001.log"
    LOG2="report_bus_0003.log"
    ;;
  walk)
    LOG1="myphone_walking_airtel_mahimahi"
    LOG2="myphone_walking_sumit_airtel_mahimahi"
    ;;
  *)
    echo "[ERROR] Invalid TRACE_TYPE: $TRACE_TYPE"
    exit 1
    ;;
esac

# Terminal 1
gnome-terminal --title="Inside Client" -- bash -c \
"ssh arani@192.168.226.151 -t \
'cd Shubham/projects/NetColab/ && mm-link $TRACE_DIR/$LOG1 $TRACE_DIR/$LOG1 -- bash -c \"./inside_mahimahi_client.sh\"; bash'"

sleep 2

# Terminal 2
gnome-terminal --title="Inside Helper" -- bash -c \
"ssh arani@192.168.226.151 -t \
'cd Shubham/projects/NetColab/ && mm-link $TRACE_DIR/$LOG2 $TRACE_DIR/$LOG2 -- bash -c \"./inside_mahimahi_helper.sh\"; bash'"

# # Terminal 1
# gnome-terminal -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && mm-link ./mahimahi_with_scaling_20/report_car_0001.log ./mahimahi_with_scaling_20/report_car_0001.log; bash'"
# gnome-terminal --title="Inside Client" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && mm-link ./mahimahi_with_scaling_20/report_car_0001.log ./mahimahi_with_scaling_20/report_car_0001.log -- bash -c \"./inside_mahimahi_client.sh\"; bash'"

sleep 2

# # # Terminal 2
# gnome-terminal --title="Inside Helper" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && mm-link ./mahimahi_with_scaling_20/report_car_0004.log ./mahimahi_with_scaling_20/report_car_0004.log -- bash -c \"./inside_mahimahi_helper.sh\"; bash'"

# sleep 2

# Terminal 3
gnome-terminal --title="Outside Client" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && ./outside_mahimahi_client.sh; bash'"
sleep 2

# Terminal 4
gnome-terminal --title="Outside Helper" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && ./outside_mahimahi_helper.sh; bash'"

echo "[INFO] All terminals launched."

## Full path to the video directory
#VIDEO_DIR="/home/nrl/Shubham/projects/Netcolab/SegmentBased/Experiment_Videos"

## Run VLC with fullscreen on the chosen video
#vlc --fullscreen "$VIDEO_DIR/$VIDEO" &

sleep 2
echo "[INFO] Starting clock..."
python3 "$CLOCK_SCRIPT" &



