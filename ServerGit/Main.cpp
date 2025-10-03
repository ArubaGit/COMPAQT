/////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////WORKING CODE BEFORE MANUAL BUFFERING///////////////////////////////////////



#include <iostream>
#include <vector>
#include <thread>
#include <mutex>
#include <chrono>
#include <condition_variable>
#include <queue>
#include <array>
#include <fstream>
#include <string>
#include <cstring>
#include <sstream>
#include <filesystem>
#include <cstdlib>
#include <netinet/in.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netinet/sctp.h>
#include <cassert>
#include "ForeGroundDetection.h"
#include "SchedulerHandler.h"
#include <stdint.h>
#include <stdio.h>
#include <sched.h> 
#include <picosocks.h>
#include <picoquic_utils.h>
#include <autoqlog.h>
#include "picoquic_sample.h"
#include "picoquic_packet_loop.h"
#include <picoquic_internal.h>
// #include "picoquic_bbr.h"


int iterations = 1200;
std::string backgroundDirectory = "bg/";
std::string foregroundDirectory = "fg/";

// Function to generate timestamp in milliseconds
long long getCurrentTimestamp() {
auto now = std::chrono::system_clock::now();
auto now_ms = std::chrono::time_point_cast<std::chrono::milliseconds>(now);
auto epoch = now_ms.time_since_epoch();
long long timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(epoch).count();
return timestamp_ms;
}


class EvictingQueue {
private:
    int _size;
    int drops = 0;
    std::queue<std::string> _queue;
    std::mutex mtx;
    std::condition_variable cv;

public:
    EvictingQueue(int size) : _size(size) {
        //std::cout<<"EvictingQueue Constructor"<<endl;
    }
 
    // Copy constructor
    EvictingQueue(const EvictingQueue& other) {
        // Lock the mutex of the current object
        std::lock_guard<std::mutex> lock(mtx);
        
        // Copy size and drops
        _size = other._size;
        drops = other.drops;
        
        // Copy elements of the queue
        _queue = other._queue;
    }

  //EvictingQueue& operator=(const EvictingQueue& other) = delete;

    void add(const std::string& element) {
        std::unique_lock<std::mutex> lock(mtx);
        try {
            if (_queue.size() < _size) {
                _queue.push(element);
            } else {
                string popElement = _queue.front();
                _queue.pop();
                _queue.push(element);
                drops += 1;
                cout << "Dropped " << popElement << endl;
                cout << "Drop count " << drops << endl;
            }
            cv.notify_all();
        } catch (const std::exception& e) {
            // Handle exception (e.g., log error, rethrow, etc.)
            // For simplicity, this example just rethrows the exception
            throw;
        }
    }
    
    
    std::string take() {
        auto start = getCurrentTimestamp();
        std::unique_lock<std::mutex> lock(mtx); // Try acquiring the lock
        auto end = getCurrentTimestamp();
        std::cout << "Time taken to acquire lock: " << end - start << endl;
        //std::unique_lock<std::mutex> lock(mtx);
        try {
            auto start1 = getCurrentTimestamp();
            cv.wait(lock, [this]() { return
            !_queue.empty(); });
            auto end1 = getCurrentTimestamp();
            std::cout << "Time taken to get element: " << end1 - start1 << endl;
            std::string element = _queue.front();
            _queue.pop();
            return element;
        } catch (const std::exception& e) {    
            throw;
        }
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
   
   int getsize() {
    std::unique_lock<std::mutex> lock(mtx);
        return _queue.size();   
    }

};



/////////////////////////////PICOQUIC///////////////////////////////
typedef struct st_sample_server_stream_ctx_t {
    struct st_sample_server_stream_ctx_t* next_stream;
    struct st_sample_server_stream_ctx_t* previous_stream;
    uint64_t stream_id;
    FILE* F;
    uint8_t file_name[512];
    uint8_t metaData[1024];
    size_t name_length;
    size_t file_length;
    size_t file_sent;
    unsigned int is_name_read : 1;
    unsigned int is_metaData_sent : 1;
    unsigned int is_stream_reset : 1;
    unsigned int is_stream_finished : 1;
} sample_server_stream_ctx_t;

typedef struct st_sample_server_ctx_t {
    picoquic_cnx_t* cnx;
    char const* default_dir;
    size_t default_dir_len;
    sample_server_stream_ctx_t* first_stream;
    sample_server_stream_ctx_t* last_stream;
    EvictingQueue* queue;
    int connectionID;

} sample_server_ctx_t;




 sample_server_stream_ctx_t * sample_server_create_stream_context(sample_server_ctx_t* server_ctx, uint64_t stream_id)
{
    sample_server_stream_ctx_t* stream_ctx = (sample_server_stream_ctx_t*)malloc(sizeof(sample_server_stream_ctx_t));

    if (stream_ctx != NULL) {
        memset(stream_ctx, 0, sizeof(sample_server_stream_ctx_t));

        if (server_ctx->last_stream == NULL) {
            server_ctx->last_stream = stream_ctx;
            server_ctx->first_stream = stream_ctx;
        }
        else {
            stream_ctx->previous_stream = server_ctx->last_stream;
            server_ctx->last_stream->next_stream = stream_ctx;
            server_ctx->last_stream = stream_ctx;
        }
        stream_ctx->stream_id = stream_id;
    }

    return stream_ctx;
}

 int sample_server_open_stream(sample_server_ctx_t* server_ctx, sample_server_stream_ctx_t* stream_ctx)
{
    int ret = 0;
    char file_path[2048];

    //cout<<"filneame in serveropen " << stream_ctx->file_name << endl;
    /* Keep track that the full file name was acquired. */
    stream_ctx->is_name_read = 1;
    stream_ctx ->name_length = strlen(stream_ctx->file_name);

    /* Verify the name, then try to open the file */
    if (server_ctx->default_dir_len + stream_ctx->name_length + 1 > sizeof(file_path)) {
        //cout << "filepath length error" << endl;
        ret = PICOQUIC_SAMPLE_NAME_TOO_LONG_ERROR;
    }
    else {
        /* Verify that the default path is empty of terminates with "/" or "\" depending on OS,
         * and format the file path */
        size_t dir_len = server_ctx->default_dir_len;
        if (dir_len > 0) {
            memcpy(file_path, server_ctx->default_dir, dir_len);
            if (file_path[dir_len - 1] != PICOQUIC_FILE_SEPARATOR[0]) {
                file_path[dir_len] = PICOQUIC_FILE_SEPARATOR[0];
                dir_len++;
            }
        }
        memcpy(file_path + dir_len, stream_ctx->file_name, stream_ctx->name_length);
        file_path[dir_len + stream_ctx->name_length] = 0;
        printf("FilePath: %s\n", file_path);
        /* Use the picoquic_file_open API for portability to Windows and Linux */
        stream_ctx->F = picoquic_file_open(file_path, "rb");

        if (stream_ctx->F == NULL) {
            cout << "null file pointer " << endl;
            ret = PICOQUIC_SAMPLE_NO_SUCH_FILE_ERROR;
        }
        else {
            /* Assess the file size, as this is useful for data planning */
            long sz;
            fseek(stream_ctx->F, 0, SEEK_END);
            sz = ftell(stream_ctx->F);

            if (sz <= 0) {
                printf("closefileerror\n");
                stream_ctx->F = picoquic_file_close(stream_ctx->F);
                ret = PICOQUIC_SAMPLE_FILE_READ_ERROR;
            }
            else {
                stream_ctx->file_length = (size_t)sz;
                printf("File length of file %s is : %zu\n",file_path, stream_ctx->file_length);

                fseek(stream_ctx->F, 0, SEEK_SET);
                ret = 0;
                cout << "Sending file " << file_path << " on path " << server_ctx->connectionID << endl;
            }
        }
    }

    return ret;
}

 void sample_server_delete_stream_context(sample_server_ctx_t* server_ctx, sample_server_stream_ctx_t* stream_ctx)
{
    /* Close the file if it was open */
    if (stream_ctx->F != NULL) {
        stream_ctx->F = picoquic_file_close(stream_ctx->F);
    }

    /* Remove the context from the server's list */
    if (stream_ctx->previous_stream == NULL) {
        server_ctx->first_stream = stream_ctx->next_stream;
    }
    else {
        stream_ctx->previous_stream->next_stream = stream_ctx->next_stream;
    }

    if (stream_ctx->next_stream == NULL) {
        server_ctx->last_stream = stream_ctx->previous_stream;
    }
    else {
        stream_ctx->next_stream->previous_stream = stream_ctx->previous_stream;
    }

    /* release the memory */
    free(stream_ctx);
}

 void sample_server_delete_context(sample_server_ctx_t* server_ctx)
{
    /* Delete any remaining stream context */
    while (server_ctx->first_stream != NULL) {
        sample_server_delete_stream_context(server_ctx, server_ctx->first_stream);
    }

    /* release the memory */
    free(server_ctx);
}


 int sample_server_callback(picoquic_cnx_t* cnx,
    uint64_t stream_id, uint8_t* bytes, size_t length,
    picoquic_call_back_event_t fin_or_event, void* callback_ctx, void* v_stream_ctx)
{
    int ret = 0;
    sample_server_ctx_t* server_ctx = (sample_server_ctx_t*)callback_ctx;
    sample_server_stream_ctx_t* stream_ctx = (sample_server_stream_ctx_t*)v_stream_ctx;
    server_ctx->cnx = cnx;
    
    /* If this is the first reference to the connection, the application context is set
     * to the default value defined for the server. This default value contains the pointer
     * to the file directory in which all files are defined.
     */
    // printf("Callback invoked: event = %d, stream_id = %ld and length %zu\n", fin_or_event, stream_id, length);
    if (callback_ctx == NULL || callback_ctx == picoquic_get_default_callback_context(picoquic_get_quic_ctx(cnx))) {
        server_ctx = (sample_server_ctx_t *)malloc(sizeof(sample_server_ctx_t));
        if (server_ctx == NULL) {
            /* cannot handle the connection */
            picoquic_close(cnx, PICOQUIC_ERROR_MEMORY);
            return -1;
        }
        else {
            sample_server_ctx_t* d_ctx = (sample_server_ctx_t*)picoquic_get_default_callback_context(picoquic_get_quic_ctx(cnx));
            if (d_ctx != NULL) {
                memcpy(server_ctx, d_ctx, sizeof(sample_server_ctx_t));
            }
            else {
                /* This really is an error case: the default connection context should never be NULL */
                memset(server_ctx, 0, sizeof(sample_server_ctx_t));
                server_ctx->default_dir = "";
            }
            picoquic_set_callback(cnx, sample_server_callback, server_ctx);
        }
    }

    if (ret == 0) {
        switch (fin_or_event) {
        case picoquic_callback_stream_data:
        case picoquic_callback_stream_fin:
            if (stream_ctx == NULL) {
                //printf("first here\n");
            stream_ctx = sample_server_create_stream_context(server_ctx, stream_id);
            }

            if (stream_ctx != NULL) {
                //printf("then here\n");
                // Adjust this to dynamically read the client message
                char received_msg[1024];  // Adjust size as necessary
                size_t available = sizeof(received_msg) - stream_ctx->name_length - 1;

                if (length > available) {
                    // Error case if the message is too long
                    sample_server_delete_stream_context(server_ctx, stream_ctx);
                    (void)picoquic_reset_stream(cnx, stream_id, PICOQUIC_SAMPLE_NAME_TOO_LONG_ERROR);
                } else {
                    if (length > 0) {
                        // Append the received data to the message buffer
                        memcpy(received_msg + stream_ctx->name_length, bytes, length);
                        stream_ctx->name_length += length;
                    }

                    if (fin_or_event == picoquic_callback_stream_fin) {
                        // Null-terminate the message
                        received_msg[stream_ctx->name_length] = 0;

                        // Print the received message from the client
                        printf("Message received from client: %s on streamID %ld\n", received_msg, stream_id);
                        
                      
                        // Send the filename first
                        string line = server_ctx->queue->take();   // Replace with dynamic filename if needed
                       



                        //cout<<"I have taken"<<endl;
                        std::vector<std::string> string;
                        std::istringstream iss(line);
                        std::string token;
                        while (std::getline(iss, token, '_')) { // Splitting the string using '_' delimiter
                            string.push_back(token);
                        }
                        
                        std::string bgTiles;
                        int numBGTiles;
                        std::string tmpFile = string[0];
                        std::string fgTiles = string[1].substr(0, string[1].length() - 1); 

                        if (string[2] == "") {                                           
                            bgTiles = "00";
                            numBGTiles = 1;
                        } else {
                            bgTiles = string[2].substr(0, string[2].length() - 1);
                            numBGTiles = std::stoi(string[4]);
                        }
                        int pathID = std::stoi(string[5]);
                        int numFGTiles = std::stoi(string[3]);
                        cout<<tmpFile<<endl;
                       // cout<<"++++++++++++++++++++++++"<<endl;


                        const char* filename = tmpFile.c_str();
                        size_t filename_len = strlen(filename);

                        long long timestamp = getCurrentTimestamp();

                        //const char* header = line.c_str();
                        // line += "_" + to_string(timestamp) + "_nrl";
                        // const char* metaData = line.c_str();
                        // size_t metaData_len = strlen(metaData);

                        // // Create header as a concatenated string
                        std::stringstream metaDataStream;
                        if( pathID == server_ctx->connectionID ){
                                            metaDataStream << tmpFile << "_0_" << fgTiles << "_" << bgTiles << "_" << numFGTiles << "_" << numBGTiles << "_" << pathID << "_" << timestamp << "nrl";
                                            server_ctx->default_dir = foregroundDirectory.c_str();
                                            server_ctx->default_dir_len = strlen(foregroundDirectory.c_str()) ;
                        }
                        else{
                            metaDataStream << tmpFile << "_1_" << fgTiles << "_" << bgTiles << "_" << numFGTiles << "_" << numBGTiles << "_" << 1-pathID << "_" << timestamp << "nrl";
                            server_ctx->default_dir = backgroundDirectory.c_str();
                            server_ctx->default_dir_len = strlen(backgroundDirectory.c_str()) ;
                        }
                        // metaDataStream << tmpFile << "@" << fgTiles << "@" << bgTiles << "@" << numFGTiles << "@" << numBGTiles << "@" << pathID << "@" <<timestamp << "nrl";
                        //                 std::string metaDataStr = metaDataStream.str();

                        // fgTiles = "01,02,03,04,05,06,07";
                        // headerStream << tmpFile  << fgTiles<< bgTiles  << numFGTiles  << numBGTiles  << pathID <<timestamp;
                        //                 std::string headerStr = headerStream.str();

                        std::string metaDataStr = metaDataStream.str();
                        // Convert std::string to const char*
                        const char* metaData = metaDataStr.c_str();
                        size_t metaData_len = strlen(metaData);

                        //picoquic_add_to_stream(cnx, stream_id, (const uint8_t*)&filename_len, sizeof(filename_len), 0);
                        picoquic_add_to_stream(cnx, stream_id, (const uint8_t*)metaData, metaData_len, 0);
                        //cout<<"sending header "<< metaData << endl;

                         // Copy the metaData into stream_ctx->metaData
                        strncpy((char*)stream_ctx->metaData, metaData, sizeof(stream_ctx->metaData) - 1);
                        stream_ctx->metaData[sizeof(stream_ctx->metaData) - 1] = '\0';

                        // Copy the filename into stream_ctx->file_name
                        strncpy((char*)stream_ctx->file_name, filename, sizeof(stream_ctx->file_name) - 1);
                        stream_ctx->file_name[sizeof(stream_ctx->file_name) - 1] = '\0';
                            
                        int stream_ret = sample_server_open_stream(server_ctx, stream_ctx);
                        if (stream_ret == 0) {
                            // If data needs to be sent, set the context as active
                            //printf("marking streamID: %ld active\n", 1);
                            ret = picoquic_mark_active_stream(cnx, stream_id, 1, stream_ctx);
                        } else {
                            // If the file could not be read, reset the stream
                            printf("deleting\n");
                            sample_server_delete_stream_context(server_ctx, stream_ctx);
                            (void) picoquic_reset_stream(cnx, stream_id, stream_ret);
                        }

                    }
                }
            }
            break;
        case picoquic_callback_prepare_to_send:
            //printf("sending %s\n", stream_ctx->file_name);
            /* Active sending API */
            if (stream_ctx == NULL) {
                /* This should never happen */
            }
            else if (stream_ctx->F == NULL) {
                /* Error, asking for data after end of file */
            }
            else {
                /* Check if the filename has already been sent */
                 //out << "hello12345 "<< stream_ctx->is_name_read << endl;
                 //picoquic_clear_stream(cnx, stream_id);
                if (0){//!stream_ctx->is_metaData_sent) {
                    /* Send the filename first */
                    //cout << "hello12345 "<< strlen(stream_ctx->metaData) << endl;
                    size_t available = length < strlen(stream_ctx->metaData) ? length : strlen(stream_ctx->metaData) ;
                    uint8_t* buffer = picoquic_provide_stream_data_buffer(bytes, available, 0, 1);
                    if (buffer != NULL) {
                        memcpy(buffer, stream_ctx->metaData, available);
                        stream_ctx->is_metaData_sent = 1;
                        ret = 0;
                        //printf("Filename sent\n");
                    } else {
                        ret = -1;
                    }
                    
                }
                else{
                    /* Implement the zero copy callback */
                    //printf("sending on streamID: %ld\n", stream_id);
                   //size_t len = CHUNK_SIZE;
                    size_t available = stream_ctx->file_length - stream_ctx->file_sent;
                    int is_fin = 0;
                    uint8_t* buffer;
                    //picoquic_stream_data_buffer_argument_t *data_ctx = (picoquic_stream_data_buffer_argument_t*)bytes;

                    if (available > length) {
                        available = length;
                        is_fin = 0;
                        //printf("setting isfin to 0\n");
                        //data_ctx->allowed_space = CHUNK_SIZE;
                    
                    }

                    buffer = picoquic_provide_stream_data_buffer(bytes, available, is_fin, !is_fin);
                    if (buffer != NULL) {
                        size_t nb_read = fread(buffer, 1, available, stream_ctx->F);

                        if (nb_read != available) {
                            /* Error while reading the file */
                            //printf("hello\n");
                            sample_server_delete_stream_context(server_ctx, stream_ctx);
                            (void)picoquic_reset_stream(cnx, stream_id, PICOQUIC_SAMPLE_FILE_READ_ERROR);
                        }
                        else {
                            // FILE* file = fopen("Send.txt" , "a");
                            // if(file == NULL){
                            //     perror("Error opening file");
                            // }

                            // for(size_t i = 0; i < available ; i++){
                            //     fprintf(file, "%02X ", bytes[i]);
                            //     if((i + 1) % 16 == 0){
                            //         fprintf(file, "\n");
                            //     }
                            // }
                            // fprintf(file, "\n------------------------\n");
                            // fclose(file);

                            stream_ctx->file_sent += available;
                            // printf("File %s length sent: %zu\n", stream_ctx->file_name, stream_ctx->file_sent);

                            if (stream_ctx->file_sent >= stream_ctx->file_length) {
                                    char EOFchars[10] = "***EOF***";  
                                    size_t EOFchars_len = strlen(EOFchars);

                                    //picoquic_add_to_stream(cnx, stream_id, (const uint8_t*)&filename_len, sizeof(filename_len), 0);
                                    picoquic_add_to_stream(cnx, stream_id, (const uint8_t*)EOFchars, EOFchars_len, 0);
                                    
                                    // Close the file and reset file_sent
                                    fclose(stream_ctx->F);
                                    stream_ctx->F = NULL;
                                    stream_ctx->file_sent = 0;
                                    stream_ctx->is_metaData_sent = 0;
                                    //memset(buffer, 0, sizeof(buffer));
                                    server_ctx->queue->viewQueue();
                                    // long long QueueStartTimeStamp = getCurrentTimestamp();
                                    string line = server_ctx->queue->take();                                   
                                    // long long QueueEndTimeStamp = getCurrentTimestamp();
                                    // cout << "-------------Queue Take Time " << QueueEndTimeStamp - QueueStartTimeStamp << "---------" << endl;
                                   
                                     

                                    //cout<<"I have taken"<<endl;
                                    std::vector<std::string> string;
                                    std::istringstream iss(line);
                                    std::string token;
                                    while (std::getline(iss, token, '_')) { // Splitting the string using '_' delimiter
                                        string.push_back(token);
                                    }
                                    
                                    std::string bgTiles;
                                    int numBGTiles;
                                    std::string tmpFile = string[0];
                                    std::string fgTiles = string[1].substr(0, string[1].length() - 1); 

                                    if (string[2] == "") {                                           
                                        bgTiles = "00";
                                        numBGTiles = 1;
                                    } else {
                                        bgTiles = string[2].substr(0, string[2].length() - 1);
                                        numBGTiles = std::stoi(string[4]);
                                    }
                                    int pathID = std::stoi(string[5]);
                                    int numFGTiles = std::stoi(string[3]);
                                    cout<<tmpFile<<endl;
                                    //cout<<"++++++++++++++++++++++++"<<endl;


                                    const char* next_filename = tmpFile.c_str();
                                     long long timestamp = getCurrentTimestamp();

                                    if (next_filename != NULL) {    
                                        //printf("Filename is %s\n" , next_filename);

                                        //picoquic_add_to_stream(cnx, stream_id, (const uint8_t*)&filename_len, sizeof(filename_len), 0);
                                        size_t next_filename_len = strlen(next_filename);
                                        // line += "_" + to_string(timestamp) + "_nrl";
                                        // const char* metaData = line.c_str();
                                        // size_t metaData_len = strlen(metaData);

                                       
                                        std::stringstream metaDataStream;
                                        if( pathID == server_ctx->connectionID ){
                                            metaDataStream << tmpFile << "_0_" << fgTiles << "_" << bgTiles << "_" << numFGTiles << "_" << numBGTiles << "_" << pathID << "_" << timestamp << "nrl";
                                            server_ctx->default_dir = foregroundDirectory.c_str();
                                            server_ctx->default_dir_len = strlen(foregroundDirectory.c_str()) ;
                                        }
                                        else{
                                            metaDataStream << tmpFile << "_1_" << fgTiles << "_" << bgTiles << "_" << numFGTiles << "_" << numBGTiles << "_" << 1-pathID << "_" << timestamp << "nrl";
                                            server_ctx->default_dir = backgroundDirectory.c_str();
                                            server_ctx->default_dir_len = strlen(backgroundDirectory.c_str()) ;
                                        }
                                        std::string metaDataStr = metaDataStream.str();
                                        //fgTiles = "01,02,03,04,05,06,07,08,09,10,11,12,13,14,15";
                                        
                                        //headerStream << tmpFile   << "_"  << "0" << fgTiles << numFGTiles <<timestamp ;
                                        // std::string headerStr = headerStream.str();

                                        // Convert std::string to const char*
                                         const char* metaData = metaDataStr.c_str();
                                        size_t metaData_len = strlen(metaData);

                                        //cout<<"The header length is "<< metaData_len << endl;

                                        //picoquic_add_to_stream(cnx, stream_id, (const uint8_t*)&filename_len, sizeof(filename_len), 0);
                                        int out = picoquic_add_to_stream(cnx, stream_id, (const uint8_t*)metaData, metaData_len, 0);
                                        // cout<<"sending header " << metaData << "with output as "<< out << endl;

                                        //picoquic_add_to_stream(cnx, stream_id, (const uint8_t*)next_filename, next_filename_len, 0);

                                         // Copy the metaData into stream_ctx->metaData
                                        strncpy((char*)stream_ctx->metaData, metaData, sizeof(stream_ctx->metaData) - 1);
                                        stream_ctx->metaData[sizeof(stream_ctx->metaData) - 1] = '\0';

                                        // Update the file name in context
                                        strncpy((char*)stream_ctx->file_name, next_filename, sizeof(stream_ctx->file_name) - 1);
                                        stream_ctx->file_name[sizeof(stream_ctx->file_name) - 1] = '\0'; // Ensure null termination
                                        
                                        int stream_ret = sample_server_open_stream(server_ctx, stream_ctx);
                                        if (stream_ret == 0) {    
                                            // Mark the stream as active
                                            //printf("marking streamID: %ld active for next file: %s\n", stream_id, next_filename);
                                            ret = picoquic_mark_active_stream(cnx, stream_id, 1, stream_ctx);
                                        }
                                        else {
                                            // Handle error opening the next file
                                            printf("error opening next file: %s\n", next_filename);
                                            //sample_server_delete_stream_context(server_ctx, stream_ctx);
                                            //(void)picoquic_reset_stream(cnx, stream_id, PICOQUIC_SAMPLE_FILE_READ_ERROR);
                                        }
                                } else {
                                    // No more files to send, send FIN
                                    is_fin = 1;
                                    printf("fin flag to 1\n");
                                    sample_server_delete_stream_context(server_ctx, stream_ctx);
                                    (void)picoquic_reset_stream(cnx, stream_id, 0);
                                }
                            }
                    }
                    }
                    else {
                    /* Should never happen according to callback spec. */
                        ret = -1;
                    }
            }
            }
            break;
        case picoquic_callback_stream_reset: /* Client reset stream #x */
        case picoquic_callback_stop_sending: /* Client asks server to reset stream #x */
            if (stream_ctx != NULL) {
                /* Mark stream as abandoned, close the file, etc. */
                sample_server_delete_stream_context(server_ctx, stream_ctx);
                picoquic_reset_stream(cnx, stream_id, PICOQUIC_SAMPLE_FILE_CANCEL_ERROR);
            }
            break;
        case picoquic_callback_stateless_reset: /* Received an error message */
        case picoquic_callback_close: /* Received connection close */
        case picoquic_callback_application_close: /* Received application close */
            /* Delete the server application context */
            sample_server_delete_context(server_ctx);
            picoquic_set_callback(cnx, NULL, NULL);
            break;
        case picoquic_callback_version_negotiation:
            /* The server should never receive a version negotiation response */
            break;
        case picoquic_callback_stream_gap:
            /* This callback is never used. */
            break;
        case picoquic_callback_almost_ready:
        case picoquic_callback_ready:
            /* Check that the transport parameters are what the sample expects */
            break;
        default:
            /* unexpected */
            break;
        }
    }

    return ret;
}

////////////////////////////////////////////////////////////////////////////////////// PICOQUIC CODE ENDED /////////////////////////////////////////////////////////////////////////////////




class ScreenCapture {

private:
    EvictingQueue& primaryQueue;
    EvictingQueue& helperQueue;
    int iterations;
    ForegroundDetection& fgDetector;
    TilesOfFGAndBG& tiles;
    Scheduler& scheduler;
    bool isLive;
    std::vector<std::string> qps;
    std::vector<std::string> lastSchedule;
    int stickiness = 2;

public:
    ScreenCapture(EvictingQueue& primaryQueue, EvictingQueue& helperQueue, int iterations,
        ForegroundDetection& fgDetector, TilesOfFGAndBG& tiles, Scheduler& scheduler, bool isLive)
        : primaryQueue(primaryQueue), helperQueue(helperQueue), iterations(iterations), fgDetector(fgDetector),
          tiles(tiles), scheduler(scheduler), isLive(isLive) {
         
        // qps=readQPFile("QP_bus_badminton.txt");
        qps=readQPFile("QP_bus_Video2.txt");

        // std::cout << "Contents of qps:" << std::endl;
        // for (const auto& qp : qps) {
        //     std::cout << qp << std::endl;
            //}
    }

    std::vector<std::string> readQPFile(const std::string& filename) {
        std::ifstream file(filename);
        std::vector<std::string> lines;
        std::string line;

        if (!file.is_open()) {
            std::cerr << "Error: Could not open file " << filename << std::endl;
            return lines;
        }

        while (std::getline(file, line)) {
            lines.push_back(line);
        }

        if (file.bad()) {
            std::cerr << "Error: An error occurred while reading the file " << filename << std::endl;
        }

        file.close();
        return lines;
    }


    std::vector<std::string> split(const std::string& str, char delimiter) {
        std::vector<std::string> tokens;
        std::string token;
        std::istringstream tokenStream(str);
        while (std::getline(tokenStream, token, delimiter)) {
            tokens.push_back(token);
        }
        return tokens;
    }
    


    void captureScreen() {
        bool coldStartPhase = true;
        std::string scheduleFile = "schedule.txt";
        for (int i = 0; i < iterations; i++) {
            std::string s = "out" + std::to_string(i);

            try {
                // Detecting foreground
                long long fgScheduleTimeStamp = getCurrentTimestamp();
                // auto fgScheduleTime = std::chrono::system_clock::now();
                std::thread fgDetectionThread(&ForegroundDetection::run, &fgDetector);
               // fgDetectionThread.detach();
               // cout << "The control came here " << endl;
                // For generating both fg and bg together
                std::string command;
                if (isLive) {
                    command = "bash capture_live.sh 25 4 Saved/" + s + ".yuv";
                } else {
                    command = "bash capture.sh 25 4 Saved/" + s + ".yuv";
                }
                system(command.c_str());
                
                //cout << "Now I am waiting " << endl;
                fgDetectionThread.join();
                //cout << "Wait is over continuing " << endl;

                std::string fgTiles = tiles.getFGTiles();
                std::string bgTiles = tiles.getBGTiles();
                //cout<<"BGTILESSSSS "<<bgTiles<<endl;
                //cout<<"FGTILESSSSSS "<<fgTiles<<endl;

                // std::string fgTiles = "01,02,03,04,05,06,07,08,09,10,11,12,13,14,15";
                // std::string bgTiles = "01,";

                std::string fgQp = "24";
                std::string bgQP = "24";
                std::vector<std::string> fgTileIndx = split(fgTiles, ',');
                std::vector<std::string> bgTileIndx = split(bgTiles, ',');
                int numFGTiles = fgTileIndx.size();
                int numBGTiles = bgTileIndx.size();
                std::vector<std::string> outString;
                int numShiftedTiles;
                std::string newBGTiles;
                int pathId = 0;

                // Cold start phase to get estimates first
                if (coldStartPhase) {
                    Estimates& fastPath = (scheduler.getEstimatesFastPath());
                    Estimates& slowPath = (scheduler.getEstimatesSlowPath());

                    // std::cout << "Fast path RTT: " << fastPath.isColdStartPhaseRTT() << std::endl;
                    // std::cout << "Fast path BW: " << fastPath.isColdStartPhaseBW() << std::endl;
                    // std::cout << "Slow path RTT: " << slowPath.isColdStartPhaseRTT() << std::endl;
                    // std::cout << "Slow path BW: " << slowPath.isColdStartPhaseBW() << std::endl;
                    
                   if (!fastPath.isColdStartPhaseRTT() &&
                    !fastPath.isColdStartPhaseBW() &&
                    !slowPath.isColdStartPhaseRTT() &&
                    !slowPath.isColdStartPhaseBW()) {
                    coldStartPhase = false;
                    std::cout << "Cold start phase ended" << std::endl;
                    }
                    newBGTiles = bgTiles;
                    
                } 
                else {
                    std::string fgFilePath = "fg/out" + std::to_string(i - 1) + ".mp4";
                    std::string bgFilePath = "bg/out" + std::to_string(i - 1) + ".mp4";

                    std::ifstream fgFile(fgFilePath, std::ios::binary | std::ios::ate);
                    std::ifstream bgFile(bgFilePath, std::ios::binary | std::ios::ate);

                    if (!fgFile.is_open()) {
                        std::cerr << "Error: Couldn't open foreground file: " << fgFilePath << std::endl;
                    }
                    if (!bgFile.is_open()) {
                        std::cerr << "Error: Couldn't open background file: " << bgFilePath << std::endl;
                    }
                    long fgFileSize = fgFile.tellg();
                    long bgFileSize = bgFile.tellg();
                    fgFile.close();
                    bgFile.close();
                    
                    
                    if (i % stickiness == 0 || lastSchedule.empty()) {
                        std::string scheduleInput = std::to_string(numFGTiles) + "_" + std::to_string(fgFileSize) + "_" + std::to_string(numBGTiles) + "_" + std::to_string(bgFileSize);
                    
                        //cout<<"This is scheduler input sent "<<scheduleInput<<endl;
                        std::string scheduleOutput = scheduler.getSchedule(scheduleInput) + "\n";

                        // cout<<"?????????????????????This is the scheduler output???????????????????"<<scheduleOutput<<endl;
                        // std::ofstream scheduleStream(scheduleFile, std::ios::app);
                        // if(scheduleStream.is_open()){
                        //     scheduleStream << scheduleOutput;
                        //     scheduleStream.close();
                        // }

                        outString = split(scheduleOutput, '_');
                        lastSchedule = split(scheduleOutput + "_" + std::to_string(numFGTiles) + "_" + std::to_string(numBGTiles) + "_" + fgTiles + "_" + bgTiles, '_');
                    } else {
                        outString = lastSchedule;
                        fgTiles = outString[6];
                        bgTiles = outString[7];
                        fgTileIndx = split(fgTiles, ',');
                        bgTileIndx = split(bgTiles, ',');
                        numFGTiles = std::stoi(outString[4]);
                        numBGTiles = std::stoi(outString[5]);
                    }

                    pathId = std::stoi(outString[0]);
                    // cout<<"% PathID %"<< pathId <<endl;
                    numShiftedTiles = std::stoi(outString[1]);
                    if (numShiftedTiles > 0) {
                        for (int o = 0; o < numShiftedTiles; o++) {
                            fgTiles += bgTileIndx[o] + ",";
                            newBGTiles = bgTiles.substr(3 * (o + 1));
                        }
                        numFGTiles += numShiftedTiles;
                        numBGTiles -= numShiftedTiles;
                    } else {
                        newBGTiles = bgTiles;
                    }
                }

                std::vector<std::string> fgBGQP = split(qps[i], ' ');
                fgQp = fgBGQP[2];
                bgQP = fgBGQP[3];

                // fgTiles = "01,02,03,04,05,06,07,08,09,10,11,12,13,14,15";
                // newBGTiles = "";
                // numBGTiles = 0;

                // std::ofstream qpFile("QP_car_video2.txt", std::ios_base::app);
                // qpFile << " [fgQP_bgQP_numFGTiles_numBGTiles_segIndex] " << fgQp << " " << bgQP << " " << numFGTiles << " " << numBGTiles << " " << i << " " << std::chrono::system_clock::now().time_since_epoch().count() << "\n";
                // qpFile.close();

                std::string encodeCommand;
                if (numBGTiles != 0) {
                    encodeCommand = "bash capture_only_gpac.sh Saved/" + s + ".yuv 25 4x4 " + fgQp + " " + newBGTiles + " fg/" + s + ".mp4 " + bgQP + " " + fgTiles + " bg/" + s + ".mp4";
                } else {
                    encodeCommand = "bash capture_only_gpac_nobg.sh Saved/" + s + ".yuv 25 4x4 " + fgQp + " fg/" + s + ".mp4 " + bgQP + " " + fgTiles + " bg/" + s + ".mp4";
                    cout<<"--------"<<"no BG"<<"--------"<<endl;    
                }
                //cout<<"--------"<<encodeCommand<<"--------"<<endl;
                system(encodeCommand.c_str());
                
                std::string element = s + ".mp4_" + fgTiles + "_" + newBGTiles + "_" + std::to_string(numFGTiles) + "_" + std::to_string(numBGTiles) + "_" + std::to_string(pathId);
                //std::string element = "file.txt_" + fgTiles + "_" + newBGTiles + "_" + std::to_string(numFGTiles) + "_" + std::to_string(numBGTiles) + "_" + std::to_string(pathId);
                // long long QueueStartTimeStamp = getCurrentTimestamp();
                this->primaryQueue.add(element);
                // long long QueueEndTimeStamp = getCurrentTimestamp();
                // cout << "Addind time Primary " << QueueEndTimeStamp - QueueStartTimeStamp << endl;
                this->helperQueue.add(element);
                //  long long QueueEndTimeStamp1 = getCurrentTimestamp();
                // cout << "Addind time Helper " << QueueEndTimeStamp1 - QueueEndTimeStamp << endl;
                //primaryQueue.viewQueue();
                //helperQueue.viewQueue(); 

                
                //long long fgScheduleEndTimeStamp = getCurrentTimestamp();
                //cout << "Capturing time difference " << fgScheduleEndTimeStamp - fgScheduleTimeStamp << endl;
            } catch (const std::exception& e) {
                std::cerr << e.what() << std::endl;
            }
        }
    }

    void run() {        
        //cout<<"I am inside capture screen class run method"<<endl;
        //this_thread::sleep_for(10000ms);
        captureScreen();
     
    }



   
};

class SendingClass  {
    // int sendBufferSize = 1000; 
    std::string fileDir;
    EvictingQueue* queue;
    int mainPathID;
    int port;                 
    //std::vector<sctp_assoc_t> channels;
    public:
        SendingClass(EvictingQueue& queue, std::string fileDirectory, int pathID, int port) 
            : queue(&queue), fileDir(fileDirectory), mainPathID(pathID), port(port)  {   // std::vector<sctp_assoc_t> channels) {
         
    }
    std::vector<uint8_t> readFile(std::string filename) {
        std::ifstream file(filename, std::ios::binary);
        if (file) {
            file.seekg(0, std::ios::end);
            std::streampos fileSize = file.tellg();
            file.seekg(0, std::ios::beg);
            std::vector<uint8_t> buffer(fileSize);
            if (file.read(reinterpret_cast<char*>(buffer.data()), fileSize)) {
                return buffer;
            } else {
                std::cout << "Error in reading file" << std::endl;
                return {};
            }
        } else {
            return {};
        }
    }
    
    

    void run() {
        try {
            /////////////////////// Starting PICOQUIC SERVER ////////////////////////
            //cout <<"hello\n";
            int ret = 0;
            picoquic_quic_t* quic = NULL;
            char const* qlog_dir = PICOQUIC_SAMPLE_SERVER_QLOG_DIR;
            uint64_t current_time = 0;
            sample_server_ctx_t default_context = { 0 };
            string server_cert = "cert.pem";
            string server_key = "key.pem";

            default_context.default_dir = fileDir.c_str();
            default_context.default_dir_len = strlen(fileDir.c_str()) ;
            default_context.queue = this->queue;
            default_context.connectionID = mainPathID;
            
            // cout << "Thread " << default_context.connectionID << " running on CPU: " << sched_getcpu() << std::endl;

            printf("Starting Picoquic Sample server on port %d\n", port);
            printf("Serving files from %s\n", fileDir.c_str());

            /* Create the QUIC context for the server */
            current_time = picoquic_current_time();
            /* Create QUIC context */
            quic = picoquic_create(8, server_cert.c_str(), server_key.c_str(), NULL, PICOQUIC_SAMPLE_ALPN,
                sample_server_callback, &default_context, NULL, NULL, NULL, current_time, NULL, NULL, NULL, 0);

            if (quic == NULL) {
                fprintf(stderr, "Could not create server context\n");
                ret = -1;
            }
            else {
                picoquic_set_cookie_mode(quic, 2);

                picoquic_set_default_congestion_algorithm(quic, picoquic_bbr_algorithm);

                picoquic_set_log_level(quic,1);

                picoquic_set_key_log_file_from_env(quic);

            }

         

            if (ret == 0) {
                ret = picoquic_packet_loop(quic, port, 0, 0, 0, 0, NULL, NULL);
            }

            /* And finish. */
            printf("Server exit, ret = %d\n", ret);

            /* Clean up */
            if (quic != NULL) {
                picoquic_free(quic);
            }


        } catch (std::exception& e) {
            std::cout << e.what() << std::endl;
        }
    }
};




    int main() {
        // Default parameters
        FGDetectionType fgDetectionType; 
        int timestampSendingInterval = 400;
        int RTTTimeout = 800;
        int primaryPort = 6002;
        int secondaryPort = 6003;
        int rttChannelPortPrimary = 8001;
        int rttChannelPortSecondary = 8002;
        int controlChannelHandlerPortPrimary = 8003;
        int controlChannelHandlerPortHelper = 8004;
        int saliencyDetectorProcessConnectionPort = 9002;
        string device = "cuda"; 
        int hmEstimateWindow = 5;
        float minConfidenceForForegroundDetection = 0.5F;
        bool liveExperiment = false;
        string detectionType = fgDetectionType.saliency; //"face" or "saliency"

        try {
        int result = std::system("bash clean.sh");
        if (result != 0) {
            std::cerr << "Error executing the shell command" << std::endl;
        }
        std::cout << "Files Cleaned" << std::endl;
        } catch (const std::exception& e) {
        std::cerr << "Exception caught: " << e.what() << std::endl;
        
        }

       

        Estimates estimatesForPrimaryPath;
        Estimates estimatesForSecondaryPath;
       

        //////////////////////////// FG Detection ////////////////////////////////
        if (detectionType == fgDetectionType.saliency) {
        // Launch saliency detector thread
            std::thread saliencyDetector([&]() {
                SaliencyDetector detector(saliencyDetectorProcessConnectionPort, device);
                detector.run(); // assuming your SaliencyDetector has a run() method
            });
            saliencyDetector.detach();
            this_thread::sleep_for(4000ms);
        }

        TileDims tileDims;
        TilesOfFGAndBG tiles;

        ForegroundDetection fgDetector(tileDims, tiles, minConfidenceForForegroundDetection, detectionType, saliencyDetectorProcessConnectionPort);
        //int arr= tileDims.getTileForFGDetectionHashMap().at("1280x720").at(1)[1];
        //std::cout <<"This is the array " <<arr<<endl;

        ////////////////////////// Scheduler /////////////////////////////
        Scheduler scheduler(estimatesForPrimaryPath, estimatesForSecondaryPath);
        // Print addresses of the estimates
        //std::cout << "Address of estimatesForPrimaryPath: " << &estimatesForPrimaryPath << std::endl;
        
        //std::cout << "Address of estimatesForSecondaryPath: " << &estimatesForSecondaryPath << std::endl;

        try{
        EvictingQueue primaryQueue(2);
        EvictingQueue helperQueue(2);   
        
        ////////////////////////// Control Channels ////////////////////////////
        
    //     std::cout << "Starting Control Channels" << std::endl;
    //     RTTHandler rttHandlerPrimary(rttChannelPortPrimary, RTTTimeout, 0, timestampSendingInterval, hmEstimateWindow, estimatesForPrimaryPath);
    //     RTTHandler rttHandlerHelper(rttChannelPortSecondary, RTTTimeout, 1, timestampSendingInterval, hmEstimateWindow, estimatesForSecondaryPath);

    //     std::thread rttPrimaryThread(&RTTHandler::run, &rttHandlerPrimary);
    // //    this_thread::sleep_for(1000ms);
    //     std::thread rttHelperThread(&RTTHandler::run, &rttHandlerHelper);
       
          
    //     ControlChannelHandler controlChannelHandlerPrimary(controlChannelHandlerPortPrimary, 0, hmEstimateWindow, estimatesForPrimaryPath);
    //     // this_thread::sleep_for(1000ms);
    //     ControlChannelHandler controlChannelHandlerHelper(controlChannelHandlerPortHelper, 1, hmEstimateWindow, estimatesForSecondaryPath);
 

    //     std::thread controlChannelPrimaryThread(&ControlChannelHandler::run, &controlChannelHandlerPrimary);
    //     std::thread controlChannelHelperThread(&ControlChannelHandler::run, &controlChannelHandlerHelper);
    //     ////////////////////////// Videos Channels /////////////////////////////
    //     std::cout << "Starting Video Channels"<<std::endl;

    //     SendingClass FGSender(primaryQueue, foregroundDirectory, 0, primaryPort);
    //     std::thread FGSenderThread(&SendingClass::run, &FGSender);
    //     this_thread::sleep_for(5000ms);
    //     SendingClass BGSender(helperQueue, backgroundDirectory, 1, secondaryPort);
    //     std::thread BGSenderThread(&SendingClass::run, &BGSender);
      



        ScreenCapture sc(primaryQueue, helperQueue, iterations, fgDetector, tiles, scheduler, liveExperiment);
        // this_thread::sleep_for(7000ms);
        std::thread screenCaptureThread(&ScreenCapture::run, &sc);
        
        screenCaptureThread.join();
        
        // FGSenderThread.join();
        // BGSenderThread.join();

        // rttPrimaryThread.join();
        // rttHelperThread.join();
        // controlChannelHelperThread.join();
        // controlChannelPrimaryThread.join();


        }
        catch (std::exception& e) {
            std::cout << e.what() << std::endl;

        }

        // while (true) {
        //     for (int conn = 0; conn < 2; conn++) {
        //         if (!channels[conn].isOpen()) {
        //             if (conn == 0 && !estimatesForPrimaryPath.getChannelStatus()) {
        //                 estimatesForPrimaryPath.setChannelStatus(true);
        //                 std::cout << "Primary status made down" << std::endl;
        //                 // Implement reconnecting logic for primary
        //             } else if (conn == 1 && !estimatesForSecondaryPath.getChannelStatus()) {
        //                 estimatesForSecondaryPath.setChannelStatus(true);
        //                 std::cout << "Secondary status made down" << std::endl;
        //                 // Implement reconnecting logic for secondary
        //             }
        //         }
        //     }
        // }

        // Implement join for threads if needed
    }



