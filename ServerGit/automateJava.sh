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
OUTPUT_DIR="/home/nrl/Desktop/Aruba/Code/Server/outputFiles_sctp_9mintest1"
EXT="txt"

# Find next available output filename
i=1
while [[ -f "$OUTPUT_DIR/${BASE_NAME}${i}.${EXT}" ]]; do
    ((i++))
done

OUTPUT_FILE="$OUTPUT_DIR/${BASE_NAME}${i}.${EXT}"

echo "[INFO] Syncing time..."
sudo timedatectl set-ntp true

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

## Terminal 1
#gnome-terminal --title="Inside Client" -- bash -c \
#"ssh arani@192.168.226.151 -t \
#'cd Shubham/projects/NetColab/ && mm-link $TRACE_DIR/$LOG1 $TRACE_DIR/$LOG1 -- bash -c \"./inside_mahimahi_client.sh\"; bash'"
#
#sleep 2
#
## Terminal 2
#gnome-terminal --title="Inside Client" -- bash -c \
#"ssh arani@192.168.226.151 -t \
#'cd Shubham/projects/NetColab/ && mm-link $TRACE_DIR/$LOG1 $TRACE_DIR/$LOG1 -- bash -c \"./inside_mahimahi_client.sh\"; bash'"
#
#sleep 2
#
## Terminal 2
#gnome-terminal --title="Inside Helper" -- bash -c \
#"ssh arani@192.168.226.151 -t \
#'cd Shubham/projects/NetColab/ && mm-link $TRACE_DIR/$LOG2 $TRACE_DIR/$LOG2 -- bash -c \"./inside_mahimahi_helper.sh\"; bash'"
#
## # Terminal 1
## gnome-terminal -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && mm-link ./mahimahi_with_scaling_20/report_car_0001.log ./mahimahi_with_scaling_20/report_car_0001.log; bash'"
## gnome-terminal --title="Inside Client" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && mm-link ./mahimahi_with_scaling_20/report_car_0001.log ./mahimahi_with_scaling_20/report_car_0001.log -- bash -c \"./inside_mahimahi_client.sh\"; bash'"
#
#sleep 2
#
## # # Terminal 2
## gnome-terminal --title="Inside Helper" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && mm-link ./mahimahi_with_scaling_20/report_car_0004.log ./mahimahi_with_scaling_20/report_car_0004.log -- bash -c \"./inside_mahimahi_helper.sh\"; bash'"
#
## sleep 2
#
## Terminal 3
#gnome-terminal --title="Outside Client" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && ./outside_mahimahi_client.sh; bash'"
#sleep 2
#
## Terminal 4
#gnome-terminal --title="Outside Helper" -- bash -c "ssh arani@192.168.226.151 -t 'cd Shubham/projects/NetColab/ && ./outside_mahimahi_helper.sh; bash'"
#
#echo "[INFO] All terminals launched."

## Full path to the video directory
#VIDEO_DIR="/home/nrl/Shubham/projects/Netcolab/SegmentBased/Experiment_Videos"

## Run VLC with fullscreen on the chosen video
#vlc --fullscreen "$VIDEO_DIR/$VIDEO" &

sleep 2
echo "[INFO] Starting clock..."
python3 "$CLOCK_SCRIPT" &

# Start ffmpeg with the chosen path
##ffmpeg -video_size 200x140 -framerate 4 -f x11grab -i :0.0+48,90 -t 285 -r 4 "$FULL_PATH"
#ffmpeg -video_size 303x62 -framerate 4 -f x11grab -i :0.0+50,152 -t 285 -r 4 "$FULL_PATH"

# For nrl pc
#ffmpeg -video_size 198x146 -framerate 4 -f x11grab -i :0.0+50,100 -c:v libx264 -t 285 -r 4 /home/nrl/Shubham/projects/Netcolab/SegmentBased/clockVideos/out_snip.mp4


#### Old
## !/bin/bash
#
#
#
##outputfilename
#BASE_NAME="output"
#
#CLOCK_SCRIPT="/home/nrl/Desktop/Aruba/Code/Server/new_clock_serv.py"
#SERVER_DIR="/home/nrl/Desktop/Aruba/Code/Server"
#
## Set the base directory and base name
#OUTPUT_DIR="/home/nrl/Desktop/Aruba/Code/Server/outputFiles"
#EXT="txt"
#
## # Find next available output filename
## i=1
## while [[ -f "$OUTPUT_DIR/${BASE_NAME}${i}.${EXT}" ]]; do
##     ((i++))
## done
#
## OUTPUT_FILE="$OUTPUT_DIR/${BASE_NAME}${i}.${EXT}"
#
#echo "[INFO] Syncing time..."
#sudo timedatectl set-ntp true
#
#
#sleep 3
#echo "[INFO] Starting clock..."
#python3 "$CLOCK_SCRIPT" &
#
#sleep 3
#
#echo "[INFO] Starting screen recording..."
#
## Directory where files should be saved
#SAVE_DIR="/home/nrl/Shubham/projects/Netcolab/SegmentBased/Multipath_With_Scheduler/WithOpenCVPlayer_PerPktTimestamp/Clock"
#mkdir -p "$SAVE_DIR"  # Ensure directory exists
#
## Base name and extension
#BASE_NAME="output_sctp_9mins"
#EXT="mp4"
#FILENAME="${BASE_NAME}.${EXT}"
#FULL_PATH="${SAVE_DIR}/${FILENAME}"
#
#i=1
## Loop to find a non-existing filename
#while [ -f "$FULL_PATH" ]; do
#    FILENAME="${BASE_NAME}${i}.${EXT}"
#    FULL_PATH="${SAVE_DIR}/${FILENAME}"
#    ((i++))
#done
#
## Start ffmpeg with the chosen path
##ffmpeg -video_size 200x140 -framerate 4 -f x11grab -i :0.0+48,90 -t 285 -r 4 "$FULL_PATH"
#ffmpeg -video_size 303x62 -framerate 4 -f x11grab -i :0.0+50,152 -t 285 -r 4 "$FULL_PATH"
#
#echo "[SUCCESS] Recording complete. Saved to $FULL_PATH"
