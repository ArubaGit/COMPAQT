#include <iostream>
#include <opencv2/opencv.hpp>
#include <opencv2/highgui/highgui.hpp>
#include <thread>
#include <future>
#include <vector>
#include <fstream>
#include <chrono>
#include <ctime>
#include "SchedulerHandler.h"
#include <unistd.h>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "TilesDims.h"
#include <filesystem>
#include <experimental/filesystem>
#include <stdio.h> 
#include <sys/ipc.h> 
#include <sys/msg.h> 
#include <string>
#include <tuple>
#include <sstream>
#include <iomanip> 

#include <stdint.h>
#include <stdio.h>
#include <picoquic.h>
#include <picoquic_utils.h>
#include <picosocks.h>
#include <autoqlog.h>
#include <picoquic_packet_loop.h>
#include "picoquic_sample.h"

#define HEADER_SIZE 74  // Fixed header size  
using namespace std;
using namespace cv;

int iterations = 1400;
int i = 0;
cv::String primaryFolderName = "ReceiverVideos/primary/";
cv::String helperFolderName  = "ReceiverVideos/helper/";

class EvictingQueue {
private:
    int _size;
    int drops;
    std::queue<std::string> _queue;
    int pollWaitTime;
    std::mutex mtx;
    std::condition_variable cv;

public:
    
    // Default constructor
    EvictingQueue() : _size(0), pollWaitTime(0) {
        //cout<<"Evicting queue cosntructor"<<endl;
    }
    
    EvictingQueue(int size, int pollWaitTimeInMillis) : _size(size), drops(0), pollWaitTime(pollWaitTimeInMillis) {
         //cout<<"Evicting queue cosntructor"<<endl;
    }

      // Copy constructor
    EvictingQueue(const EvictingQueue& other) {
        _size = other._size;
        drops = other.drops;
        pollWaitTime = other.pollWaitTime;
        // Copy the elements of the queue
        _queue = other._queue;
    }

    // Copy assignment operator
    EvictingQueue& operator=(const EvictingQueue& other) {
        if (this != &other) {
            _size = other._size;
            drops = other.drops;
            pollWaitTime = other.pollWaitTime;
            // Clear current queue
            while (!_queue.empty()) {
                _queue.pop();
            }
            // Copy elements from other queue
            std::queue<std::string> tmp = other._queue;
            while (!tmp.empty()) {
                _queue.push(tmp.front());
                tmp.pop();
            }
        }
        return *this;
    }

    void add(const std::string& element) {
        std::unique_lock<std::mutex> lock(mtx);
        if (_queue.size() < _size) {
            _queue.push(element);
        } else {
            string popElement = _queue.front();
            _queue.pop();
            _queue.push(element);
            drops++;
            cout << "Dropped " << popElement << endl;
            cout << "Drop count " << drops << endl;
        }
        cv.notify_all();
        //cout<<"Added "<<element<<endl;
    }

    int getDrops() {
        return drops;
    }

    std::string take() {
        std::unique_lock<std::mutex> lock(mtx);
        // Check if the queue is empty
        while (_queue.empty()) {
        // Wait for a specified duration for the condition variable to be notified
        if (cv.wait_for(lock, std::chrono::milliseconds(pollWaitTime)) == std::cv_status::timeout) {
            // If wait times out, break the loop
            break;
        }
    }
        if (!_queue.empty()) {
            std::string element = _queue.front();
            _queue.pop();
            return element;
        }
        return ""; // Or throw an exception for timeout
    }

    int size() {
        std::unique_lock<std::mutex> lock(mtx);
        return _queue.size();
    }
    void viewQueue() {
        std::unique_lock<std::mutex> lock(mtx);
        std::cout << "Contents of the queue:" << std::endl;
        
        // Create a copy of the queue
        std::queue<std::string> copyQueue = _queue;

        // Iterate over the elements of the copied queue and print them
        while (!copyQueue.empty()) {
            std::cout << copyQueue.front() << std::endl;
            copyQueue.pop();
        }
    }
};

// Function to extract header information from the file
    std::tuple<long long, std::string, std::string, std::streampos> readHeader(const std::string& fileName) {
    std::ifstream inFile(fileName, std::ios::binary);
    if (!inFile) {
        std::cerr << "Error: Couldn't open file for reading." << std::endl;
        return std::make_tuple(0L, "", "", 0);
    }
    //cout<<"Opened file "<<fileName<<" for reading header" << endl;

    inFile.seekg(0, std::ios::end); // Move file pointer to end
    std::streampos fileSize = inFile.tellg(); // Get file size

    std::string content;
    char ch;
    int underscoreCount = 0;
    bool foundFirstUnderscore = false;
    bool foundSecondUnderscore = false;
    bool foundThirdUnderscore = false;

    std::string timestampStr;
    std::string segmentIndexStr;
    std::string tilesStr;

    for (std::streampos i = fileSize - 1; i >= 0; i=i-1) {
        inFile.seekg(i);
        inFile.get(ch);
        if (ch == '_') {
            underscoreCount++;
            if (underscoreCount == 1 && !foundFirstUnderscore) {
                foundFirstUnderscore = true;
                continue; // Skip this underscore
            } else if (underscoreCount == 2 && !foundSecondUnderscore) {
                foundSecondUnderscore = true;
                continue; // Skip this underscore
            } else if (underscoreCount == 3 && !foundThirdUnderscore) {
                foundThirdUnderscore = true;
                continue; // Skip this underscore
            }
        }
        if (foundFirstUnderscore && !foundSecondUnderscore) {
            segmentIndexStr = ch + segmentIndexStr; // Collect segment index
        } else if (foundSecondUnderscore && !foundThirdUnderscore) {
            tilesStr = ch + tilesStr; // Collect tiles
        } else if (foundThirdUnderscore && timestampStr.size() < 13) {
            timestampStr = ch + timestampStr; // Collect timestamp
        }
    }

    inFile.close(); // Close the file

    // std::cout << "Timestamp1: " << timestampStr << " Of file " << fileName << std::endl;
    // std::cout << "Segment Index1: " << segmentIndexStr << std::endl;
    // std::cout << "Foreground Tiles1: " << tilesStr << std::endl;
    // std::cout << "File size1: " << fileSize << " bytes" << std::endl;

    // Convert collected strings to appropriate types
    long long timestamp = 0L;

    try {
        timestamp = std::stoll(timestampStr);
    } catch (const std::invalid_argument& e) {
        std::cerr << "Error: Invalid argument while parsing timestamp." << std::endl;
        return std::make_tuple(0L, "", "", 0);
    } catch (const std::out_of_range& e) {
        std::cerr << "Error: Out of range value while parsing timestamp." << std::endl;
        return std::make_tuple(0L, "", "", 0);
    }
    
    
    return std::make_tuple(timestamp, segmentIndexStr, tilesStr, fileSize);
}


    long long getCurrentTimestamp() {
        auto now = std::chrono::system_clock::now();
        auto now_ms = std::chrono::time_point_cast<std::chrono::milliseconds>(now);
        auto epoch = now_ms.time_since_epoch();
        long long timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(epoch).count();
        return timestamp_ms;
        }

    // Function to create a header from Timestamp, SegmentIndex, and Filesize
    std::string createHeader(long long timestamp, std::string segmentIndex, std::streampos fileSize) {
        return  std::to_string(fileSize) + "_" + std::to_string(timestamp) + "_" + segmentIndex;
    }



typedef struct st_sample_client_stream_ctx_t {
    struct st_sample_client_stream_ctx_t* next_stream;
    uint64_t stream_id;
    FILE* F;
    size_t bytes_received;
    size_t total_bytes_received;
    uint64_t remote_error;
    size_t message_sent_length;
    unsigned int is_file_open : 1;
    unsigned int is_stream_reset : 1;
    unsigned int is_stream_finished : 1;
    unsigned int is_message_sent : 1;
    unsigned int is_header_read : 1;

    size_t header_bytes_received;   // Tracks received header bytes
    size_t header_length;           // Length of the header (68 bytes)
    char header_buffer[100];  
} sample_client_stream_ctx_t;

typedef struct st_sample_client_ctx_t {
    picoquic_cnx_t* cnx;
    char const* default_dir;
    sample_client_stream_ctx_t* first_stream;
    sample_client_stream_ctx_t* last_stream;
    int nb_files_received;
    int nb_files_failed;
    int is_disconnected;
    EvictingQueue* pQueue;
    EvictingQueue* hQueue;
    char filename[1024];
    char file_path[1024];
    char header[1024];
    int connectionID;
    string segmentIndexStr;
    long long timestamp;
    string tiles;
    //string fgTiles;
    int pathID;   //On which path received
    int contentID; //What is actually foreground or background
    ControlChannelHandler* controlChannelHandler; 
} sample_client_ctx_t;


static int sample_client_create_stream(picoquic_cnx_t* cnx,
    sample_client_ctx_t* client_ctx, int count)
{
        int ret = 0;
        sample_client_stream_ctx_t* stream_ctx = (sample_client_stream_ctx_t*) malloc(sizeof(sample_client_stream_ctx_t));

        if (stream_ctx == NULL) {
            fprintf(stdout, "Memory Error, cannot create stream\n");
            ret = -1;
        }
        else {
            memset(stream_ctx, 0, sizeof(sample_client_stream_ctx_t));

            if (client_ctx->first_stream == NULL) {
                client_ctx->first_stream = stream_ctx;
                client_ctx->last_stream = stream_ctx;
            }
            else {
                client_ctx->last_stream->next_stream = stream_ctx;
                client_ctx->last_stream = stream_ctx;
            }

            stream_ctx->stream_id = picoquic_get_next_local_stream_id(client_ctx->cnx, count);

            /* Mark the stream as active. The callback will be asked to provide data when 
            * the connection is ready. */
            ret = picoquic_mark_active_stream(cnx, stream_ctx->stream_id, 1, stream_ctx);
            if (ret != 0) {
                fprintf(stdout, "Error %d, cannot initialize stream\n", ret);
            }
            else {
                printf("Opened stream with ID %ld\n", stream_ctx->stream_id);
            }
        }
        return ret;
}

static void sample_client_report(sample_client_ctx_t* client_ctx)
{
    sample_client_stream_ctx_t* stream_ctx = client_ctx->first_stream;

    while (stream_ctx != NULL) {
        char const* status;
        if (stream_ctx->is_stream_finished) {
            status = "complete";
        }
        else if (stream_ctx->is_stream_reset) {
            status = "reset";
        }
        else {
            status = "unknown status";
        }
        printf(" %s, received %zu bytes", status, stream_ctx->bytes_received);
        if (stream_ctx->is_stream_reset && stream_ctx->remote_error != PICOQUIC_SAMPLE_NO_ERROR){
            char const* error_text = "unknown error";
            switch (stream_ctx->remote_error) {
            case PICOQUIC_SAMPLE_INTERNAL_ERROR:
                error_text = "internal error";
                break;
            case PICOQUIC_SAMPLE_NAME_TOO_LONG_ERROR:
                error_text = "internal error";
                break;
            case PICOQUIC_SAMPLE_NO_SUCH_FILE_ERROR:
                error_text = "no such file";
                break;
            case PICOQUIC_SAMPLE_FILE_READ_ERROR:
                error_text = "file read error";
                break;
            case PICOQUIC_SAMPLE_FILE_CANCEL_ERROR:
                error_text = "cancelled";
                break;
            default:
                break;
            }
            printf(", error 0x%" PRIx64 " -- %s", stream_ctx->remote_error, error_text);
        }
        printf("\n");
        stream_ctx = stream_ctx->next_stream;
    }
}

static void sample_client_free_context(sample_client_ctx_t* client_ctx)
{
    sample_client_stream_ctx_t* stream_ctx;

    while ((stream_ctx = client_ctx->first_stream) != NULL) {
        client_ctx->first_stream = stream_ctx->next_stream;
        if (stream_ctx->F != NULL) {
            (void)picoquic_file_close(stream_ctx->F);
        }
        free(stream_ctx);
    }
    client_ctx->last_stream = NULL;
}


int sample_client_callback(picoquic_cnx_t* cnx,
    uint64_t stream_id, uint8_t* bytes, size_t length,
    picoquic_call_back_event_t fin_or_event, void* callback_ctx, void* v_stream_ctx)
{
    int ret = 0;
    sample_client_ctx_t* client_ctx = (sample_client_ctx_t*)callback_ctx;
    sample_client_stream_ctx_t* stream_ctx = (sample_client_stream_ctx_t*)v_stream_ctx;

    if (client_ctx == NULL) {
        /* This should never happen, because the callback context for the client is initialized 
         * when creating the client connection. */
        return -1;
    }

    //cout << "Callback on stream ID " << stream_id << endl; 
    if (ret == 0) {
        switch (fin_or_event) {
        case picoquic_callback_stream_data:
             

            //printf("Data arrived on stream %ld\n", stream_ctx->stream_id);
            //printf("Receiving %zu bytes\n", length);
            if (stream_ctx == NULL) {
                /* This is unexpected, as all contexts were declared when initializing the connection. */
                return -1;
            } else if (stream_ctx->is_stream_reset || stream_ctx->is_stream_finished) {
                /* Unexpected: receive after fin */
                return -1;
            } else {
                
             
                    ////////////////////////////////////
            std::string tiles;
            std::string bgTiles;
            long long timestamp;
            std::string segmentIndexStr;
            int pathID;
            std::string filename;
            uint8_t* data_ptr = bytes; // Pointer to traverse incoming data
            
            

            // FILE *file = fopen("Received.txt", "a"); // Open in append mode
            // if (file == NULL) {
            //     perror("Error opening file");
            // }
            //  //printf("RECEIVED DATA\n");
            // for (size_t i = 0; i < length; i++) {
            //     fprintf(file, "%02X ", bytes[i]);
            //     if ((i + 1) % 16 == 0) { // Optional: new line every 16 bytes for readability
            //         fprintf(file, "\n");
            //     }
            // }
            // fprintf(file, "\n--------------------------------------------------\n");
            //  fclose(file);
          

            if (strncmp((const char*)bytes, "***EOF***", 9) == 0) {
                //printf("End of file received: ***EOF***\n");
                picoquic_file_close(stream_ctx->F);
                stream_ctx->F = NULL;
                stream_ctx->is_file_open = 0;
                client_ctx->nb_files_received++;
                stream_ctx->total_bytes_received += stream_ctx->bytes_received;
                stream_ctx->is_header_read = 0;
                stream_ctx->header_buffer[0] = '\0';
                stream_ctx->header_bytes_received = 0;
                stream_ctx->header_length = 0;
                



                int fileSize = stream_ctx->bytes_received;
                // printf("Total bytes for file %s received: %ld\n", client_ctx->filename, stream_ctx->bytes_received);
                stream_ctx->bytes_received = 0;
                printf("Total files received: %d\n", client_ctx->nb_files_received);
                //printf("Total bytes received: %ld\n", stream_ctx->total_bytes_received);
            
                           

                long long timestamp1;
                std::string segmentIndexStr1;
                std::string tilesStr1;
                std::streampos fileSize1 = 0;
                std::string header;

                std::string tilesStr;

                // std::tie(timestamp1, segmentIndexStr1, tilesStr1,fileSize1) = readHeader(client_ctx->file_path);
                //  // Display the results
                // std::cout << "----Timestamp1: " << timestamp1 << " Of file " <<client_ctx->file_path<<std::endl;
                // std::cout << "----Segment Index1: " << segmentIndexStr1 << std::endl;
                // std::cout << "----Foreground Tiles1: " << tilesStr1 << std::endl;
                // std::cout << "----File size1: " << fileSize1 << " bytes" << std::endl;

                // Display the results
                // std::cout << "Timestamp: " << client_ctx -> timestamp << " Of file " <<client_ctx->file_path<<std::endl;
                // std::cout << "Segment Index: " << client_ctx->segmentIndexStr << std::endl;
                // //std::cout << "Foreground Tiles: " << tilesStr << std::endl;
                // std::cout << "File size: " << fileSize << " bytes" << std::endl;

                //cout << "PPAATTHH ID " << client_ctx->pathID << endl;
                // cout << "BBGGTILES " << client_ctx->bgTiles << endl;
                // cout << "FFGGTILES " << client_ctx->fgTiles << endl;

                // cout << "PPAATTHH ID " << pathID << endl;
                //cout << "Connection ID" << client_ctx->connectionID << endl;

                //if(client_ctx->pathID == 0)
                    tilesStr = client_ctx->tiles;
                // else
                //     tilesStr = client_ctx->bgTiles;
                    
                //cout << "TilesStr for file " << client_ctx->file_path <<" is" << tilesStr << endl;

                            
                // long long addTimeStampStart = getCurrentTimestamp();
                if(client_ctx->contentID == 0)
                        client_ctx->pQueue->add(std::string(client_ctx->file_path) + "_" + tilesStr + "_" + client_ctx->segmentIndexStr);
                else
                    client_ctx->hQueue->add(std::string(client_ctx->file_path) + "_" + tilesStr + "_" + client_ctx->segmentIndexStr);
                // long long addTimeStampEnd = getCurrentTimestamp();

                // cout << "Adding Queue Delay " << addTimeStampEnd - addTimeStampStart << endl;
                // cout << "Added " << client_ctx->file_path << endl;

                // header = createHeader(timestamp1, segmentIndexStr1, fileSize1); 
                // client_ctx->queue->add(std::string(client_ctx->file_path) + "_" + tilesStr + "_" + segmentIndexStr1);

                //client_ctx->queue->viewQueue(); 
                header = createHeader(client_ctx->timestamp, client_ctx->segmentIndexStr, fileSize);  
                client_ctx->controlChannelHandler->sendStats(header);

                    
        }


            else if (stream_ctx->is_header_read ) {
                // Write remaining data (excluding the header) to the file
                //printf("Writing %zu bytes to the disk\n", remaining_length);
                int bytes_written;
                bytes_written = fwrite(data_ptr, length, 1, stream_ctx->F);
                // cout <<"Bytes written = " << bytes_written << " ";
                if (bytes_written != 1) {
                    // Could not write file to disk
                    fprintf(stderr, "Could not write data to disk.\n");
                    return -1;
                } else {
                    //     FILE *file = fopen("Write.txt", "a"); // Open in append mode
                    //     if (file == NULL) {
                    //         perror("Error opening file");
                    //     }
                    //    // printf("WRITTEN DATA2\n");
                    //     for (size_t i = 0; i < length; i++) {
                    //         fprintf(file, "%02X ", data_ptr[i]);
                    //         if ((i + 1) % 16 == 0) { // Optional: new line every 16 bytes for readability
                    //             fprintf(file,"\n");
                    //         }
                    //     }
                    //     fprintf(file, "\n--------------------------------------------------\n");
                    //      fclose(file);
                    stream_ctx->bytes_received += length;
                    // cout << "File" << client_ctx->file_path << " bytes received: " << stream_ctx->bytes_received << " at time " << getCurrentTimestamp() << " on ConnectionID" << client_ctx->connectionID << endl ;
                }
            }


            else {
                // Process data to read the header
                size_t remaining_length = length; // Track how much data is left to process

                while (remaining_length > 0 && !stream_ctx->is_header_read) {
                    // Append the incoming data to the header buffer
                    if (stream_ctx->header_bytes_received < sizeof(stream_ctx->header_buffer) - 1) {
                        stream_ctx->header_buffer[stream_ctx->header_bytes_received++] = *data_ptr++;
                        remaining_length--;

                        //  printf("Current header buffer (%zu bytes): '%.*s'\n",
                        // stream_ctx->header_bytes_received,
                        // (int)stream_ctx->header_bytes_received,
                        // stream_ctx->header_buffer);

                    } else {
                        return -1; // Or handle gracefully
                    }


                    // Check if the last three characters in the buffer are "$$$"
                    if (stream_ctx->header_bytes_received >= 3 &&
                        stream_ctx->header_buffer[stream_ctx->header_bytes_received - 1] == 'l' &&
                        stream_ctx->header_buffer[stream_ctx->header_bytes_received - 2] == 'r' &&
                        stream_ctx->header_buffer[stream_ctx->header_bytes_received - 3] == 'n') {
                        
                        // Mark the header as read
                        stream_ctx->is_header_read = 1;

                        // Null-terminate the header for easier handling if needed
                        stream_ctx->header_buffer[stream_ctx->header_bytes_received] = '\0';

                        printf("Header received: %s length %zu\n", stream_ctx->header_buffer, stream_ctx->header_bytes_received);
                    }
                }
                if(stream_ctx->is_header_read){
                    // Check if the last three characters are "nrl" and remove them
                    std::string header = stream_ctx->header_buffer;
                    if (header.length() >= 3 && header.substr(header.length() - 3) == "nrl") {
                        // Remove the last three characters
                        header = header.substr(0, header.length() - 3);
                    }

                    // Parse the header string into components
                        std::vector<std::string> components;
                        std::istringstream iss(header);
                        std::string token;

                        while (std::getline(iss, token, '_')) {
                            components.push_back(token);
                        }

                        // // Print the components
                        // std::cout << "Parsed components:" << std::endl;
                        // for (const auto& component : components) {
                        //     std::cout << component << std::endl;
                        // }

                        if (components.size() > 5){
                        //cout << "It " << header <<" has componenets " << components.size() << endl;
                        // Extract specific values based on header structure
                        filename = components[0]; // Filename, e.g., "out0.mp4"
                        // Extract the number after "out" and before ".mp4"
                        size_t start_pos = filename.find("out") + 3; // Start after "out"
                        size_t end_pos = filename.find(".mp4"); // Find the position of ".mp4"
                        
                        // Extract the number as a string
                        std::string number_str = filename.substr(start_pos, end_pos - start_pos);
                        
                        // Convert to an integer and format it to a 4-digit string
                        int number = std::stoi(number_str);
                        std::ostringstream formatted_number;
                        formatted_number << std::setw(4) << std::setfill('0') << number;

                        // Create the four-digit formatted string
                        segmentIndexStr = formatted_number.str();
                        client_ctx->segmentIndexStr = segmentIndexStr;

                        // Output the extracted and formatted value
                        //std::cout << "Filename number: " << segmentIndexStr << std::endl;
                        //tiles = components[2].substr(0, components[1].length() ); // Foreground tiles, e.g., "01,02,03,..."
                        auto contentID = std::stoi(components[1]);
                        client_ctx->contentID = contentID;
                        //cout << "ContentID "<< contentID << endl;
                        if(client_ctx->contentID == 0)
                            tiles = components[2];
                        else
                            tiles = components[3];
                    // cout << "tiles "<< tiles << endl;
                        client_ctx->tiles = tiles;
                    

                        //auto numTiles = components[3];
                        //int numFGTiles;
                        // if (components[2] == "") {                                           
                        //     bgTiles = "00";
                        //     numBGTiles = 1;
                        // } else {
                        //     bgTiles = components[2].substr(0, components[2].length() );
                        //     try {
                        //     numBGTiles = std::stoi(components[4]);  // Foreground tile count
                        // } catch (const std::exception& e) {
                        //     std::cerr << "Error parsing background tile count: " << e.what() << std::endl;
                        //     return -1;
                        // }

                        // }

                        //cout << "bgTiles "<< bgTiles << endl;
                        // client_ctx->bgTiles = bgTiles;
                        //cout << "numTiles "<< numTiles << endl;
                        // try {
                        //     numFGTiles = std::stoi(components[3]);  // Foreground tile count
                        // } catch (const std::exception& e) {
                        //     std::cerr << "Error parsing foreground tile count: " << e.what() << std::endl;
                        //     return -1;
                        // }// Foreground tile count
                        //cout << "numfgTiles "<< numFGTiles << endl;
                        pathID = std::stoi(components[6]);     // Path ID
                        //cout << "%%%%Path (ContentID) ID%%%" << pathID << endl;
                        client_ctx->pathID = pathID;
                        timestamp = std::stoll(components[7]);
                        //cout << "timestamp " << timestamp << endl;
                        client_ctx-> timestamp = timestamp;

                        }

                        else {
                        std::cerr << "Error: Header does not contain enough components." << std::endl;
                        //cout << "It " << header << " hassss " << components.size() << endl;
                        //return -1;  // Handle gracefully
                        
                        }

                        components.clear();
                    
                    //     std::string filename = "out" + to_string(i) + ".mp4";
                    //    i++;

                        strncpy(client_ctx->filename, filename.c_str(), sizeof(client_ctx->filename) - 1);
                        client_ctx->filename[sizeof(client_ctx->filename) - 1] = '\0';  
                        size_t filename_len = strlen(filename.c_str());

                        // Debug print for filename
                        //printf("Filename received (length %zu): '%s'\n", filename_len, client_ctx->filename);
                        //cout<<"hellloo"<<endl;
                        if(client_ctx->contentID == 0)
                            client_ctx->default_dir = primaryFolderName.c_str();
                        else
                            client_ctx->default_dir = helperFolderName.c_str();

                        
                        size_t dir_len = strlen(client_ctx->default_dir);
                    
                        /* Copy the default directory path into file_path */
                        if (dir_len > 0 && dir_len < sizeof(client_ctx->file_path)) {
                            memcpy(client_ctx->file_path, client_ctx->default_dir, dir_len);
                            if (client_ctx->file_path[dir_len - 1] != PICOQUIC_FILE_SEPARATOR[0]) {
                                client_ctx->file_path[dir_len] = PICOQUIC_FILE_SEPARATOR[0];
                                dir_len++;
                            }
                        }
                        //cout << "Saving file in " <<   client_ctx->file_path << endl;
                    // cout << "tiles  for file "<< client_ctx->file_path << "are " << client_ctx->tiles << endl;
                        // Open the file for writing
                        snprintf(client_ctx->file_path + dir_len, sizeof(client_ctx->file_path) - dir_len, client_ctx->filename);
                        stream_ctx->F = picoquic_file_open(client_ctx->file_path, "wb");
                        if (stream_ctx->F == NULL) {
                            fprintf(stderr, "Could not open the file: %s\n", client_ctx->file_path);
                            return -1;
                        }
                        stream_ctx->is_file_open = 1;
                



                // After the header is processed, write the remaining data to the file
                if (stream_ctx->is_header_read && remaining_length > 0) {
                    if (fwrite(data_ptr, remaining_length, 1, stream_ctx->F) != 1) {
                        // Could not write file to disk
                        fprintf(stderr, "Could not write data to disk.\n");
                        return -1;
                    } else {
                        // FILE *file = fopen("Write.txt", "a"); // Open in append mode
                        // if (file == NULL) {
                        //     perror("Error opening file");
                        // }
                        // //printf("WRITTEN DATA2\n");
                        // for (size_t i = 0; i < length; i++) {
                        //     fprintf(file, "%02X ", data_ptr[i]);
                        //     if ((i + 1) % 16 == 0) { // Optional: new line every 16 bytes for readability
                        //         fprintf(file,"\n");
                        //     }
                        // }
                        // fprintf(file, "\n--------------------------------------------------\n");
                        //  fclose(file);
                        stream_ctx->bytes_received += length;
                        // printf("File %s bytes received: %ld\n", client_ctx->file_path, stream_ctx->bytes_received);
                    }
                }
        }
            }

   
                    ///////////////////////////////////////

                // std::string fgTiles;
                // std::string bgTiles;
                // long long timestamp;
                // std::string segmentIndexStr;
                // int pathID;
                //  std::string filename;

                //  if (!stream_ctx->is_file_open) {
                    // cout <<"incoming header length "<<length<<endl;
                    // size_t header_length = length > sizeof(client_ctx->header) - 1 ? sizeof(client_ctx->header) - 1 : length;

                    // // Copy header data
                    // memcpy(client_ctx->header, bytes, header_length);
                    // client_ctx->header[header_length] = '\0';  // Null-terminate

                    // // Debug print for header
                    // printf("Header received (length %zu): '%s'\n on stream id %d ", header_length, client_ctx->header, stream_id) ;



                    // // Parse the header string into components
                    // std::vector<std::string> components;
                    // std::istringstream iss(client_ctx->header);
                    // std::string token;

                    // while (std::getline(iss, token, '@')) {
                    //     components.push_back(token);
                    // }

                    // // Print the components
                    // std::cout << "Parsed components:" << std::endl;
                    // for (const auto& component : components) {
                    //     std::cout << component << std::endl;
                    // }

                //     if (components.size() >= 6){
                //     cout << "It has componenets " << components.size() << endl;
                //     // Extract specific values based on header structure
                //     filename = components[0]; // Filename, e.g., "out0.mp4"
                //     // Extract the number after "out" and before ".mp4"
                //     size_t start_pos = filename.find("out") + 3; // Start after "out"
                //     size_t end_pos = filename.find(".mp4"); // Find the position of ".mp4"
                    
                //     // Extract the number as a string
                //     std::string number_str = filename.substr(start_pos, end_pos - start_pos);
                    
                //     // Convert to an integer and format it to a 4-digit string
                //     int number = std::stoi(number_str);
                //     std::ostringstream formatted_number;
                //     formatted_number << std::setw(4) << std::setfill('0') << number;

                //     // Create the four-digit formatted string
                //     segmentIndexStr = formatted_number.str();
                //     client_ctx->segmentIndexStr = segmentIndexStr;

                //     // Output the extracted and formatted value
                //     std::cout << "Filename number: " << segmentIndexStr << std::endl;
                //     fgTiles = components[1].substr(0, components[1].length() ); // Foreground tiles, e.g., "01,02,03,..."
                //     cout << "fgTiles "<< fgTiles << endl;
                //     client_ctx->fgTiles = fgTiles;

                //     int numBGTiles;
                //     if (components[2] == "") {                                           
                //         bgTiles = "00";
                //         numBGTiles = 1;
                //     } else {
                //         bgTiles = components[2].substr(0, components[2].length() );
                //         numBGTiles = std::stoi(components[4]);
                //     }
                //     cout << "bgTiles "<< bgTiles << endl;
                //     client_ctx->bgTiles = bgTiles;
                //     cout << "numbgTiles "<< numBGTiles << endl;
                //     int numFGTiles = std::stoi(components[3]); // Foreground tile count
                //     cout << "numfgTiles "<< numFGTiles << endl;
                //     pathID = std::stoi(components[5]);     // Path ID
                //     cout << "%%%%Path ID%%%" << pathID << endl;
                //     client_ctx->pathID = pathID;
                //     timestamp = std::stoll(components[6]);
                //     cout << "timestamp " << timestamp << endl;
                //     client_ctx-> timestamp = timestamp;

                //     }

                //     else {
                //     std::cerr << "Error: Header does not contain enough components." << std::endl;
                //     cout << "It has " << components.size() << endl;
                    
                //     }

                    
                   

                   
                //     //std::string filename = "out" + to_string(i) + ".mp4";
                //    // i++;

                //     strncpy(client_ctx->filename, filename.c_str(), sizeof(client_ctx->filename) - 1);
                //     client_ctx->filename[sizeof(client_ctx->filename) - 1] = '\0';  // Ensure null-termination
                //     size_t filename_len = strlen(filename.c_str());

                //     // Debug print for filename
                //     printf("Filename received (length %zu): '%s'\n", filename_len, client_ctx->filename);
                //     cout<<"hellloo"<<endl;
                //     size_t dir_len = strlen(client_ctx->default_dir);
                   
                //     /* Copy the default directory path into file_path */
                //     if (dir_len > 0 && dir_len < sizeof(client_ctx->file_path)) {
                //         memcpy(client_ctx->file_path, client_ctx->default_dir, dir_len);
                //         if (client_ctx->file_path[dir_len - 1] != PICOQUIC_FILE_SEPARATOR[0]) {
                //             client_ctx->file_path[dir_len] = PICOQUIC_FILE_SEPARATOR[0];
                //             dir_len++;
                //         }
                //     }
                    
                //     // Open the file for writing
                //     snprintf(client_ctx->file_path + dir_len, sizeof(client_ctx->file_path) - dir_len, client_ctx->filename);
                //     stream_ctx->F = picoquic_file_open(client_ctx->file_path, "wb");
                //     if (stream_ctx->F == NULL) {
                //         fprintf(stderr, "Could not open the file: %s\n", client_ctx->file_path);
                //         return -1;
                //     }
                //     stream_ctx->is_file_open = 1;

                //     //printf("Opened file: %s\n", client_ctx->filename);

                //     // Continue processing any remaining data
                //     // if (length > filename_length) {
                //     //     bytes += filename_length;
                //     //     length -= filename_length;
                //     // } else {
                //     //     length = 0;
                //     // }
                // }

                
                
               
                
            }
            

            break;

        case picoquic_callback_stream_fin:
            printf("Stream finished on stream %ld\n", stream_ctx->stream_id);

            if (stream_ctx != NULL && stream_ctx->F != NULL) {
                /* Close the file when the stream is finished */
                picoquic_file_close(stream_ctx->F);
                stream_ctx->F = NULL; /* Reset the file pointer */
                //stream_ctx->is_stream_finished = 1;
                client_ctx->nb_files_received++;
                printf("Stream finished. Total files received: %d\n", client_ctx->nb_files_received);

                
            }
            break;
        case picoquic_callback_stop_sending: /* Should not happen, treated as reset */
            /* Mark stream as abandoned, close the file, etc. */
            printf("ResetStream\n");
            picoquic_reset_stream(cnx, stream_id, 0);
            /* Fall through */
        case picoquic_callback_stream_reset: /* Server reset stream #x */
            printf("ResetStream1\n");
            if (stream_ctx == NULL) {
                /* This is unexpected, as all contexts were declared when initializing the
                 * connection. */
                //return -1;
            }
            else if (stream_ctx->is_stream_reset || stream_ctx->is_stream_finished) {
                /* Unexpected: receive after fin */
               // return -1;
            }
            else {
                stream_ctx->remote_error = picoquic_get_remote_stream_error(cnx, stream_id);
                stream_ctx->is_stream_reset = 1;
                client_ctx->nb_files_failed++;

                // if ((client_ctx->nb_files_received + client_ctx->nb_files_failed) >= client_ctx->nb_files) {
                //     /* everything is done, close the connection */
                //     fprintf(stdout, "All done, closing the connection.\n");
                    ret = picoquic_close(cnx, 0);
                //}
            }
            break;
        case picoquic_callback_stateless_reset:
            printf("ResetStream2\n");
        case picoquic_callback_close: /* Received connection close */
            printf("I got connection close\n");
            break;
        case picoquic_callback_application_close: /* Received application close */
            fprintf(stdout, "Connection closed.\n");
            /* Mark the connection as completed */
            client_ctx->is_disconnected = 1;
            /* Remove the application callback */
            picoquic_set_callback(cnx, NULL, NULL);
            break;
        case picoquic_callback_version_negotiation:
            /* The client did not get the right version.
             * TODO: some form of negotiation?
             */
            fprintf(stdout, "Received a version negotiation request:");
            for (size_t byte_index = 0; byte_index + 4 <= length; byte_index += 4) {
                uint32_t vn = 0;
                for (int i = 0; i < 4; i++) {
                    vn <<= 8;
                    vn += bytes[byte_index + i];
                }
                fprintf(stdout, "%s%08x", (byte_index == 0) ? " " : ", ", vn);
            }
            fprintf(stdout, "\n");
            break;
        case picoquic_callback_stream_gap:
            /* This callback is never used. */
            break;
        
         case picoquic_callback_prepare_to_send:
         cout << "Sending on stream ID " << stream_id << endl;
        /* Active sending API */
        if (stream_ctx == NULL) {
            /* Decidedly unexpected */
            return -1;
        } else if (!stream_ctx->is_message_sent) {
            stream_ctx->total_bytes_received = 0;
            uint8_t* buffer;
            const char* message = "Hi Server";
            size_t message_len = strlen(message);
            size_t available = message_len - stream_ctx->message_sent_length;
            int is_fin = 1;

            /* The length parameter marks the space available in the packet */
            if (available > length) {
                available = length;
                is_fin = 0;
            }

            /* Provide the buffer to send the "Hi Server" message */
            buffer = picoquic_provide_stream_data_buffer(bytes, available, is_fin, !is_fin);
            if (buffer != NULL) {
                /* Copy the "Hi Server" message into the buffer */
                memcpy(buffer, message + stream_ctx->message_sent_length, available);
                stream_ctx->message_sent_length += available;
                stream_ctx->is_message_sent = is_fin;  // Mark as done if the whole message was sent
            } else {
                ret = -1;  // Error handling if buffer could not be retrieved
            }
        }
        break;


        case picoquic_callback_almost_ready:
            fprintf(stdout, "Connection to the server completed, almost ready.\n");
            break;
        case picoquic_callback_ready:
            /* TODO: Check that the transport parameters are what the sample expects */
            fprintf(stdout, "Connection to the server confirmed.\n");
            break;
        default:
            /* unexpected -- just ignore. */
            break;
        }
    }

    return ret;
}



static int sample_client_loop_cb(picoquic_quic_t* quic, picoquic_packet_loop_cb_enum cb_mode, 
    void* callback_ctx, void * callback_arg)
{
    int ret = 0;
    sample_client_ctx_t* cb_ctx = (sample_client_ctx_t*)callback_ctx;

    if (cb_ctx == NULL) {
        ret = PICOQUIC_ERROR_UNEXPECTED_ERROR;
    }
    else {
        switch (cb_mode) {
        case picoquic_packet_loop_ready:
            fprintf(stdout, "Waiting for packetsss.\n");
            break;
        case picoquic_packet_loop_after_receive:
            //printf("after receive\n");
            break;
        case picoquic_packet_loop_after_send:
            //printf("aFTER SEND\n");
            if (cb_ctx->is_disconnected) {
                ret = PICOQUIC_NO_ERROR_TERMINATE_PACKET_LOOP;
            }
            break;
        case picoquic_packet_loop_port_update:
            break;
        default:
            ret = PICOQUIC_ERROR_UNEXPECTED_ERROR;
            break;
        }
    }
    return ret;
}


static int sample_client_init(char const* server_name, int server_port, char const* default_dir,
    struct sockaddr_storage * server_address, picoquic_quic_t** quic, picoquic_cnx_t** cnx, sample_client_ctx_t *client_ctx)
{
    int ret = 0;
    char const* sni = PICOQUIC_SAMPLE_SNI;
    uint64_t current_time = picoquic_current_time();

    *quic = NULL;
    *cnx = NULL;

    /* Get the server's address */
    if (ret == 0) {
        int is_name = 0;

        ret = picoquic_get_server_address(server_name, server_port, server_address, &is_name);
        if (ret != 0) {
            fprintf(stderr, "Cannot get the IP address for <%s> port <%d>", server_name, server_port);
        }
        else if (is_name) {
            sni = server_name;
        }
    }

    /* Create a QUIC context. It could be used for many connections, but in this sample we
     * will use it for just one connection.
     * The sample code exercises just a small subset of the QUIC context configuration options:
     * - use files to store tickets and tokens in order to manage retry and 0-RTT
     * - set the congestion control algorithm to BBR
     * - enable logging of encryption keys for wireshark debugging.
     * - instantiate a binary log option, and log all packets.
     */
    if (ret == 0) {
        *quic = picoquic_create(1, NULL, NULL, NULL, PICOQUIC_SAMPLE_ALPN, NULL, NULL,
            NULL, NULL, NULL, current_time, NULL,
            NULL, NULL, 0);

        if (*quic == NULL) {
            fprintf(stderr, "Could not create quic context\n");
            ret = -1;
        }
            picoquic_set_default_congestion_algorithm(*quic, picoquic_bbr_algorithm);
        
    }
    /* Initialize the callback context and create the connection context.
     * We use minimal options on the client side, keeping the transport
     * parameter values set by default for picoquic. This could be fixed later.
     */

    if (ret == 0) {
        client_ctx->default_dir = default_dir;

        printf("Starting connection to %s, port %d\n", server_name, server_port);

        /* Create a client connection */
        *cnx = picoquic_create_cnx(*quic, picoquic_null_connection_id, picoquic_null_connection_id,
            (struct sockaddr*)server_address, current_time, 0, sni, PICOQUIC_SAMPLE_ALPN, 1);

        if (*cnx == NULL) {
            fprintf(stderr, "Could not create connection context\n");
            ret = -1;
        }
        else {
            /* Document connection in client's context */
            client_ctx->cnx = *cnx;
            /* Set the client callback context */
            picoquic_set_callback(*cnx, sample_client_callback, client_ctx);
            /* Client connection parameters could be set here, before starting the connection. */
            ret = picoquic_start_client_cnx(*cnx);
            if (ret < 0) {
                fprintf(stderr, "Could not activate connection\n");
            }
            else {
                /* Printing out the initial CID, which is used to identify log files */
                picoquic_connection_id_t icid = picoquic_get_initial_cnxid(*cnx);
                printf("Initial connection ID: ");
                for (uint8_t i = 0; i < icid.id_len; i++) {
                    printf("%02x", icid.id[i]);
                }
                printf("\n");
            }
        }
    }

    return ret;
}






class Stats {
    public:
    int delayInFGAndBGSegments = 0;
};

class Receiver { 

private:
    sockaddr_in socketAddress;
    int receiverChannel;
    std::string fileSavingDirectory;
    int receiverId;
    Stats stats;
    string serverIp;
    int serverPort;

    int receiveBufferSize = 2500;
    EvictingQueue* pQueue;
    EvictingQueue* hQueue;
    ControlChannelHandler* controlChannelHandler;  // Changed to reference
    std::string networkLogFileName;

public:

    Receiver(const std::string& serverIp, int serverPort, const std::string& fileDirPath,  int receiverId, EvictingQueue& pQueue, EvictingQueue& hQueue, ControlChannelHandler& CCHandler, string logfile)
    : serverIp(serverIp), serverPort(serverPort), fileSavingDirectory(fileDirPath), receiverId(receiverId), pQueue(&pQueue), hQueue(&hQueue), controlChannelHandler(&CCHandler), networkLogFileName(logfile) {
        //std::cout << "This is receiver class constructor" << std::endl;
    }

    

    void run() {
    int ret = 0;
    struct sockaddr_storage server_address;
    picoquic_quic_t* quic = NULL;
    picoquic_cnx_t* cnx = NULL;
    sample_client_ctx_t client_ctx = { 0 };
    client_ctx.pQueue = this->pQueue;
    client_ctx.hQueue = this->hQueue;
    client_ctx.controlChannelHandler = controlChannelHandler;
    client_ctx.connectionID = receiverId;

    //cout << "The receiverID is " << receiverId;
//    cout << "Thread " << client_ctx.connectionID << " running on CPU " << sched_getcpu() << endl;

    ret = sample_client_init(serverIp.c_str(), serverPort, fileSavingDirectory.c_str(),
        &server_address, &quic, &cnx, &client_ctx);

    if (ret == 0) {
        /* Initialize all the streams contexts from the list of streams passed on the API. */
      

        /* Create a stream context for all the files that should be downloaded */
        //for (int i = 0; ret == 0 && i < client_ctx.nb_files; i++) {
            ret = sample_client_create_stream(cnx, &client_ctx , 0);
            if (ret < 0) {
                fprintf(stderr, "Could not initiate stream for fi\n");
            }
        //}
    }

    /* Wait for packets */
    ret = picoquic_packet_loop(quic, 0, server_address.ss_family, 0, 0, 0, sample_client_loop_cb, &client_ctx);

    /* Done. At this stage, we could print out statistics, etc. */
    sample_client_report(&client_ctx);

    /* Save tickets and tokens, and free the QUIC context */
    if (quic != NULL) {
        picoquic_free(quic);
    }

    /* Free the Client context */
    sample_client_free_context(&client_ctx);

        
    }
};

class StitcherHelper {
private:
    string res;
    TileDims tiles;

public:
    StitcherHelper(string resolution) {
        res = resolution;
        tiles = TileDims();
    }

    void stitchFrame(Mat& source_frame, Mat& target_frame, vector<string>& tiles_str) {
        for (int i = 0; i < tiles_str.size(); i++) {
            int tile_index = stoi(tiles_str[i]);
            // cout<<tile_index<<endl;
            // cout << "Checkpoint Stitch1" << endl;

            vector<int> dim = tiles.getTileDims(res, tile_index);

            // // Print the elements of the dim vector
            // cout << "Dimensions for tile " << tile_index << ": ";
            // for (int j = 0; j < dim.size(); j++) {
            //     cout << dim[j] << " ";
            // }
            // cout << endl;


            // source_frame(Rect(dim[0], dim[1], dim[2] - dim[0], dim[3] - dim[1])).copyTo(
            //     target_frame(Rect(dim[0], dim[1], dim[2] - dim[0], dim[3] - dim[1])));
            //  cv::Rect roi(dim[0], dim[1], dim[2] - dim[0], dim[3] - dim[1]);
            // source_frame(roi).copyTo(target_frame(roi));
            source_frame(cv::Range(dim[1], dim[3]), cv::Range(dim[0], dim[2]))
                .copyTo(target_frame(cv::Range(dim[1], dim[3]), cv::Range(dim[0], dim[2])));
            // source_frame(cv::Range(dim[0], dim[2]), cv::Range(dim[1], dim[3]))
            //     .copyTo(target_frame(cv::Range(dim[0], dim[2]), cv::Range(dim[1], dim[3])));
        }
    }
};

class PlayerHelper {
private:
    EvictingQueue& primaryQueue;
    EvictingQueue& helperQueue;
    StitcherHelper stitcher;
    std::vector<std::string> previousBackground;
    std::vector<std::future<void>> results;
    Stats stats;
    long lastRenderTime;
    std::string logFile;
    cv::Mat cachedTiles;

public:
    PlayerHelper(const std::string& resolution, EvictingQueue& pQueue, EvictingQueue& hQueue, string logFile)
        : primaryQueue(pQueue), helperQueue(hQueue), stitcher(resolution), logFile(logFile) {}

    void play() {
        //cout<<"I WOKE UP"<<endl;
        bool firstRun = true;
        // Create and position the OpenCV window once
        cv::namedWindow("MainWindow", cv::WINDOW_NORMAL);
        cv::moveWindow("MainWindow", 0, 0);  

        while(true) {
            cout<<"----------------------------------Playing---------------------------" << endl;
            bool onlyFG = false;
            std::vector<std::string> helperStrings, primaryStrings;
            try {
                while (true) {
                    // long long addTimeStampStart = getCurrentTimestamp();
                    std::string primaryString = primaryQueue.take();
                    // long long addTimeStampEnd = getCurrentTimestamp();
                    // cout << "Taking Queue Delay Primary" << addTimeStampEnd - addTimeStampStart << endl;
                    if (!primaryString.empty()) {
                        // std::cout << " Took Primary string: " << primaryString << std::endl;
                        primaryStrings = split(primaryString, '_');
                        // cout<<"_____________________"<<endl;
                        // for(auto& it : primaryStrings)
                        //     cout<<it<<endl;
                        break;
                    }
                }


               
                //std::string primaryString = primaryQueue.take();
                // long long addTimeStampStart = getCurrentTimestamp();
                std::string helperString = helperQueue.take();
                // long long addTimeStampEnd = getCurrentTimestamp();
                // cout << "Taking Queue Delay Helper" << addTimeStampEnd - addTimeStampStart << endl;

               // Print the values of primaryString and helperString for debugging
                // std::cout << "Primary string: " << primaryStrings << std::endl;
                // std::cout << "Helper string::: " << helperString << std::endl;

                std::string fgFileName = "";
                std::string bgFileName = "";
                //cout<<fgFileName<<"---------------"<<bgFileName<<endl;


                std::vector<std::string> t ;
                int fgFileIndex = -1, bgFileIndex = -1;

                /////NEW CODE/////
                std::vector<std::string> y ;
                std::string cachedFileName = "";
                y = split(primaryStrings[1], ',');
                y.push_back("00");
                ////NEW CODE////
    
                //cout<< "***********************"<<endl;
                if (!helperString.empty()) {
                    
                    // Renders with previous BG if available
                    helperStrings = split(helperString, '_');
                    while (true) {
                        // Synchronizing FG and BG Tiles
                        fgFileIndex = std::stoi(primaryStrings[2]);
                        bgFileIndex = std::stoi(helperStrings[2]);
                        //cout<<fgFileIndex<<"---------------"<<bgFileIndex<<endl;
                        std::cout << "Synchronizing: " << fgFileIndex << " " << bgFileIndex << std::endl;
                        if (fgFileIndex > bgFileIndex) {
                            if (helperQueue.size() > 0) {
                                // std::cout << "Adjusted for Lag" << std::endl;
                                helperStrings = split(helperQueue.take(), '_');
                                previousBackground = helperStrings;
                            } else {
                                // std::cout << "Can't adjusted for Lag" << std::endl;
                                previousBackground = helperStrings;
                                break;
                            }
                        } else if (fgFileIndex < bgFileIndex) {
                            if (fgFileIndex > 1) {
                                std::vector<std::string> tmp = helperStrings;
                                helperStrings = previousBackground;
                                previousBackground = tmp;
                                // std::cout << "Adjusted for Lead" << std::endl;
                                break;
                            } else {
                                previousBackground = helperStrings;
                                // std::cout << "Can't adjusted for Lead" << std::endl;
                                break;
                            }
                        } else {
                            previousBackground = helperStrings;
                            break;
                        }
                    }


                    fgFileName = primaryStrings[0];
                    bgFileName = helperStrings[0];
                    // cout << fgFileName <<"---------------" << bgFileName << endl;
                    cachedFileName = previousBackground[0];
                    t = split(helperStrings[1], ',');
                    fgFileIndex = std::stoi(primaryStrings[2]);
                    bgFileIndex = std::stoi(helperStrings[2]);

                    if (t.size() == 1 && t[0] == "00") {
                        onlyFG = true;
                    }
                    // std::cout << "BG available, rendering with it" << std::endl;
                // } else if (helperString.empty() ) {     //&& (results[0].wait_for(std::chrono::seconds(0)) == std::future_status::ready || results[1].wait_for(std::chrono::seconds(0)) == std::future_status::ready)) {
                //     // Any one channel is down. Render of all the tiles received over one path as FG
                //     fgFileName = primaryStrings[0];
                //     fgFileIndex = std::stoi(primaryStrings[2]);
                //     onlyFG = true;
                //     std::cout << "One channel down, rendering all tiles" << std::endl;
                } else if (helperString.empty() && !previousBackground.empty()) {
                    // If no current BG but has previous render it
                    fgFileName = primaryStrings[0];
                    bgFileName = previousBackground[0];
                    t = split(previousBackground[1], ',');
                    fgFileIndex = std::stoi(primaryStrings[2]);
                    bgFileIndex = std::stoi(previousBackground[2]);

                    if (t.size() == 1 && t[0] == "00") {
                        onlyFG = true;
                    }
                    // std::cout << "No BG, rendering with last one" << std::endl;
                } else {
                    // For the first time, if no BG available render only FG
                    fgFileName = primaryStrings[0];
                    fgFileIndex = std::stoi(primaryStrings[2]);
                    onlyFG = true;
                    // std::cout << "Rendering only FG" << std::endl;
                }

                if(!fgFileName.empty()){
                    //cout<<"FgfileName " <<  fgFileName << endl;
                    //cout<<"BgfileName " <<  bgFileName << endl;

                cv::VideoCapture captFg(fgFileName);
                cv::VideoCapture captCache(fgFileName);

                if (!captFg.isOpened()) {
                std::cout << "Error: Couldn't open video fgfile:" << fgFileName<< std::endl;
                }
        
                cv::VideoCapture captBg;
                captBg = cv::VideoCapture(bgFileName);
                if (!captBg.isOpened()) {
                std::cout << "Error: Couldn't open video bgfile:" << bgFileName<< std::endl;
                }
            
                cv::Mat bgFrame;
                if (!onlyFG) {
                    captBg = cv::VideoCapture(bgFileName);
                    bgFrame = cv::Mat();
                }

                cv::Mat fgFrame;
                stats.delayInFGAndBGSegments = fgFileIndex - bgFileIndex;
                std::cout << "Rendering: FG=" << fgFileName << " BG=" << bgFileName << " Delay: " << stats.delayInFGAndBGSegments << std::endl;
                long currentRenderTime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                std::string stall = "[SFB]: " + std::to_string(currentRenderTime - lastRenderTime) + " " + std::to_string(fgFileIndex) + " " + std::to_string(bgFileIndex) + "\n";
                //std::cout << "Stall FG BG: " << stall << std::endl;
                std::ofstream logFileStream(logFile, std::ios::app);
                if (logFileStream.is_open()) {
                    logFileStream << stall;
                    logFileStream.close();
                }

                
                while (true) {
                    
                    bool retFg = captFg.read(fgFrame);
                    /////NEW CODE/////
                    if(retFg && firstRun == true){
                        cout << "Initialised cache Matrix" << fgFileIndex << endl;
                        fgFrame.copyTo(cachedTiles);
                        firstRun = false;
                    }
                    ////NEW CODE////

                    if (!onlyFG) {
                        bool retBg = captBg.read(bgFrame);
                        
                        // std::cout << "Checkpoint1" << endl;
                        if (retBg) {
                            ///NEW CODE///
                            stitcher.stitchFrame(fgFrame, cachedTiles, y);
                            stitcher.stitchFrame(bgFrame, cachedTiles, t);
                            //std::cout << "Rendering: FG=" << fgFileName << " and fgTiles=";
                            //for (const auto& tile : y) std::cout << tile << " ";
                            //std::cout << "BG=" << bgFileName << " and bgTiles=";
                            //for (const auto& tile : t) std::cout << tile << " ";
                            //std::cout << std::endl;
                            // long t3 = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                            // cout << "FG Frame : " << fgFrame.size() << endl;
                            // stitcher.stitchFrame(cachedTiles, fgFrame, t);
                            // cout << "BG Frame : " << bgFrame.size() << endl;;
                            //long t4 = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                            //cout << "[Stitching Time]: " << t4 - t3 << endl;
                        }
                    }
                    // std::cout << "Checkpoint2" << endl;
                    if(onlyFG){
                        try{
                            stitcher.stitchFrame(fgFrame, cachedTiles, y);
                            // cout << "Stitching FG and cached BG " << endl;
                            // cout << "Used cached tiles " << endl;
                        }
                        catch (const std::exception& e) {
                            //cout<<"this is error block 1"<<endl;
                            std::cerr << e.what() << std::endl;
                        }
                    }
                    // std::cout << "Checkpoint3" << endl;
                    if (retFg) {
                        cout<<"Debug"<<endl;
                        cv::imshow("MainWindow", cachedTiles);
                        cv::waitKey(40);
                    } else {
                        // cout<<"OUT OF THE LOOP"<<endl;
                        break;
                    }
                }
                
                }
            


           lastRenderTime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        } catch (const std::exception& e) {
            cout<<"this is error block"<<endl;
            //std::cerr << e.what() << std::endl;
        }
    }
}

void run() {
    //this_thread::sleep_for(chrono::milliseconds(3000));
    play();
}


private:
    std::vector<std::string> split(const std::string& s, char delimiter) {
        //cout<<"the string is "<<s<<endl;
        std::vector<std::string> tokens;
        std::istringstream iss(s);
        std::string token;
        while (std::getline(iss, token, delimiter)) {
            tokens.push_back(token);
        }
       
        return tokens;
    }
};

int main() {
    cv::String networkLagFile = "testLogFile_test.txt";
 
    std::cout << cv::getBuildInformation() << std::endl;

    cv::String serverIp = "192.168.23.48";
    cv::String helperIp = "192.168.23.48";
    //  cv::String serverIp = "127.0.0.1";
    // cv::String helperIp = "127.0.0.1";
    int serverPort = 6002;
    int helperPort = 6003;
    int rttHandlerPortPrimary = 8001;
    int rttHandlerPortHelper = 8002;
    int controlChannelHandlerPortPrimary = 8003;
    int controlChannelHandlerPortHelper = 8004;
    int timeoutOfRttHi = 2000;
    int evictingQueuesPollWaitTime = 40;
    Stats stats;

    std::string command = "bash clean.sh " + networkLagFile;

    try {
        int result = std::system(command.c_str());  // Pass the constructed command
        if (result == -1) {
            throw std::runtime_error("Failed to execute command");
        }
    } catch (const std::exception &e) {
        std::cerr << "Exception: " << e.what() << std::endl;
    }

    // Receiving Queues to share file names between receiving and stitching threads
    EvictingQueue primaryQueue(2, evictingQueuesPollWaitTime);
    EvictingQueue helperQueue(2, evictingQueuesPollWaitTime);
    vector<future<void>> results;

    // //////////////////// Control Channels //////////////////////////////////
    // // For RTT
    RTTHandler rttHandlerPrimary(serverIp, rttHandlerPortPrimary, timeoutOfRttHi, 0);
    RTTHandler rttHandlerHelper(helperIp, rttHandlerPortHelper, timeoutOfRttHi, 1);
    
    // // Start RTT threads
    std::thread rttPrimaryThread(&RTTHandler::run, &rttHandlerPrimary);
    // this_thread::sleep_for(chrono::milliseconds(1000));
    std::thread rttHelperThread(&RTTHandler::run, &rttHandlerHelper);

    // // For bandwidth and chunk completion time
    ControlChannelHandler controlChannelHandlerPrimary(serverIp, controlChannelHandlerPortPrimary, 0);
    // this_thread::sleep_for(chrono::milliseconds(2000));
    ControlChannelHandler controlChannelHandlerHelper(serverIp, controlChannelHandlerPortHelper, 1);

    ////////////////////// Video Channels ////////////////////////////////////
    cout << "Starting Video Channels" << endl;
    this_thread::sleep_for(chrono::milliseconds(1000));
    Receiver helperRecv(helperIp, helperPort, helperFolderName, 1, primaryQueue, helperQueue, controlChannelHandlerHelper, networkLagFile);
    Receiver primaryRecv(serverIp, serverPort, primaryFolderName, 0, primaryQueue, helperQueue, controlChannelHandlerPrimary, networkLagFile);
    
    // // // //vector<Receiver> receivers = {primaryRecv, helperRecv};

    PlayerHelper player("1280x720", primaryQueue, helperQueue, networkLagFile);
    
    // Start receiver and player threads
    std::thread helperRecvThread(&Receiver::run, &helperRecv);
    std::thread primaryRecvThread(&Receiver::run, &primaryRecv);
    std::thread playerThread(&PlayerHelper::run, &player);

    helperRecvThread.join();
    primaryRecvThread.join();
    playerThread.join();


    rttPrimaryThread.join();
    rttHelperThread.join();


    cout<<"we reached the end of the program"<<endl;

    return 0;
}
