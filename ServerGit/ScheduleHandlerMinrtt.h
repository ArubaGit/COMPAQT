#include <iostream>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <bitset>
#include <vector>
#include <chrono>
#include <thread>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <atomic>
#include <unordered_map>
#include <cmath>
#include <algorithm>

using namespace std;

template <typename T>
class CircularFifoQueue {
private:
    std::vector<T> buffer;
    size_t head;
    size_t count;

public:
    CircularFifoQueue(size_t size) : buffer(size), head(0), count(0) {}

    void add(const T& element) {
        buffer[head] = element;
        head = (head + 1) % buffer.size();
        if (count < buffer.size()) {
            ++count;
        }
       
    }

    const T& peek() const {
        if (count == 0) {
            throw std::out_of_range("Queue is empty");
        }
        size_t tail = (head + buffer.size() - count) % buffer.size();
        return buffer[tail];
    }

    size_t size() const {
        return count;
    }

    size_t maxSize() const {
        return buffer.size();
    }

    // Define begin function
    typename std::vector<T>::iterator begin() {
        return buffer.begin();
    }

    // Define const begin function
    typename std::vector<T>::const_iterator begin() const {
        return buffer.begin();
    }

    // Define end function
    typename std::vector<T>::iterator end() {
        return buffer.end();
    }

    // Define const end function
    typename std::vector<T>::const_iterator end() const {
        return buffer.end();
    }
};


// RunningHMCalculator Implementation
class RunningHMCalculator {
private:
    CircularFifoQueue<float>& cQueue;
    float runningSum;

public:
    RunningHMCalculator(CircularFifoQueue<float>& queue) : cQueue(queue), runningSum(0) {}

    float getHM() {
        float sum = 0;
        for (float element : cQueue) {
            if (element == 0.0) {
                sum += 1;
            } else {
                sum += (1 / element);
            }
        }
        runningSum = sum;
        return (cQueue.maxSize() / sum); // HM
    }

    float getUpdatedHM(float newValue) {
       
        if (newValue == 0.0) {
            runningSum = (runningSum - (1 / cQueue.peek())) + 1; // 1/1; considering the newValue=1
        } else {
            runningSum = (runningSum - (1 / cQueue.peek())) + (1 / newValue);
        }
        return (cQueue.maxSize() / runningSum); // new HM
    }
};


class Estimates {
    private:
        std::atomic<float> RTT{0.0F};
        std::atomic<bool> coldStartPhaseRTT{true};
 
        std::atomic<bool> isChannelDown{false};

    public:
        bool isColdStartPhaseRTT() const {
            return coldStartPhaseRTT.load();
        }

        float getRTT() const {
            return RTT.load();
        }

       
        bool getChannelStatus() const {
            return isChannelDown.load();
        }

        void setColdStartPhaseRTT(bool state) {
            coldStartPhaseRTT.store(state);
        }

        

        void setRTT(float currentRTT) {
            RTT.store(currentRTT);
        }


        void setChannelStatus(bool value) {
            isChannelDown.store(value);
        }
};


//////////////////////////RTT UDP/////////////////////////////////////
class RTTHandler { 
    private:
        int serverPort;
        sockaddr_in clientAddress;
        int clientPort;
        int timeout;
        int id;
        int bufSize;
        int timestampSendingInternal;
        CircularFifoQueue<float> evictingQueueForHM;
        RunningHMCalculator runningHMCalculator;
        Estimates &estimates;

    public:
        // Modify the constructor to create the queue internally
        RTTHandler(int serverPort, int timeout, int id, int timestampSendingInternal, size_t estimateWindowSize, Estimates& estimates) :
            serverPort(serverPort), timeout(timeout), id(id), bufSize(20), timestampSendingInternal(timestampSendingInternal),
            evictingQueueForHM(estimateWindowSize),runningHMCalculator(evictingQueueForHM), estimates(estimates) {
                
        }


        void connect() {
            //cout<<"---------------ok"<<std::endl;
            cout<<"The server port is "<<serverPort<<endl;
            // Creating UDP socket
            int socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
            if (socket_fd == -1) {
                perror("Socket creation failed");
                exit(EXIT_FAILURE);
            }
            
            // Binding to server address
            sockaddr_in serverAddress;
            memset(&serverAddress, 0, sizeof(serverAddress));
            serverAddress.sin_family = AF_INET;
            serverAddress.sin_addr.s_addr = htonl(INADDR_ANY);
            serverAddress.sin_port = htons(serverPort);

            if (bind(socket_fd, (const sockaddr*)&serverAddress, sizeof(serverAddress)) == -1) {
                perror("Bind failed");
                exit(EXIT_FAILURE);
            }

            // Receiving "Hi" message from client
            char buf[bufSize];
            socklen_t clientAddressLen = sizeof(clientAddress);
            ssize_t recv_len = recvfrom(socket_fd, buf, bufSize, 0, (sockaddr*)&clientAddress, &clientAddressLen);
            if (recv_len == -1) {
                perror("Receive from client failed");
                exit(EXIT_FAILURE);
            }

            // Log the client's address and port
            char clientIp[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &(clientAddress.sin_addr), clientIp, INET_ADDRSTRLEN);
            int clientPort = ntohs(clientAddress.sin_port);
            std::cout << "Client IP: " << clientIp << ", Client Port: " << clientPort << std::endl;


            // Sending acknowledgment back to the client
            const char* ackMsg = "HiAck";
            sendto(socket_fd, ackMsg, strlen(ackMsg), 0, (const sockaddr*)&clientAddress, sizeof(clientAddress));
            
            clientPort = ntohs(clientAddress.sin_port);
            
            cout<<"The client port is "<<clientPort<<endl;
        
            int packetSequenceNumber = 0;
            std::bitset<256> bitArray;
            while (true) {
                // Sending timestamps
                auto sentTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                long long recvTimestamp = 0;
            
                sprintf(buf, "%ld%05d", sentTimestamp, packetSequenceNumber);
                sendto(socket_fd, buf, strlen(buf), 0, (const sockaddr*)&clientAddress, sizeof(clientAddress));
                bitArray.set(packetSequenceNumber % bitArray.size(), true);
                

                // Receiving timestamp from client
                ssize_t recv_len = recvfrom(socket_fd, buf, bufSize, 0, NULL, NULL);
                if (recv_len == -1) {
                    perror("Receive from client failed");
                    exit(EXIT_FAILURE);
                }
                buf[recv_len] = '\0';
                //std::cout << "Message from client: " << buf << std::endl;
                int sequenceNumberOfReceivedPacket = atoi(buf + recv_len - 5);
                if (sequenceNumberOfReceivedPacket == packetSequenceNumber) {
                    bitArray.set(packetSequenceNumber % bitArray.size(), false);
                    std::string receivedMessage(buf);
                    std::string timestampStr = receivedMessage.substr(0, recv_len - 5);

                    recvTimestamp = std::stoll(timestampStr);
                    
                
                } 
                else {
                    bool found = false;
                    for (int i = 0; i < 4; i++) {
                        ssize_t recv_len = recvfrom(socket_fd, buf, bufSize, 0, NULL, NULL);
                        if (recv_len == -1) {
                            perror("Receive from client failed");
                            exit(EXIT_FAILURE);
                        }
                        buf[recv_len] = '\0';
                        sequenceNumberOfReceivedPacket = atoi(buf + recv_len - 5);
                        bitArray.set(sequenceNumberOfReceivedPacket % bitArray.size(), false);
                        if (sequenceNumberOfReceivedPacket == packetSequenceNumber) {
                            recvTimestamp = atol(buf);
                            found = true;
                            break;
                        }
                        //cout<<"okayfor"<<endl;
                    }
                    if (!found) {
                        continue;
                    }
                }
                
                auto currentTimeStamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                float rtt = currentTimeStamp - recvTimestamp;
                //cout<<"CurrentTS "<<currentTimeStamp<<" RcvdTS "<<recvTimestamp<<endl;
                if (rtt == 0) {
                    rtt = 1.0F;
                }

                // Cold start phase
                if (evictingQueueForHM.size() < evictingQueueForHM.maxSize()) {
                    evictingQueueForHM.add(rtt);
                    
                } else {
                    if (estimates.isColdStartPhaseRTT()) {
                        float rttHM = runningHMCalculator.getHM();
                        estimates.setColdStartPhaseRTT(false);
                        cout<<"The COLD START of the RTT is set to false "<<endl;
                        estimates.setRTT(rttHM);
                    } else {
                        if (estimates.getChannelStatus()==false) {
                            float rttHM = runningHMCalculator.getUpdatedHM(rtt);
                            evictingQueueForHM.add(rtt);
                            estimates.setRTT(rttHM);
                            std::cout << id << " Current RTT (ms): " << rtt << ", RTT HM (ms): " << rttHM << std::endl;
                        } else {
                            estimates.setRTT(10000.0F);
                            std::cout << id << " Channel down made RTT high" << std::endl;
                        }
                    }
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(timestampSendingInternal));
                packetSequenceNumber++;
            }
        }

        void run() {
            connect();
        }
    };


class ControlChannelHandler {
    private:
        int sockfd;
        int bufSize;
        int id;
        CircularFifoQueue<float> evictingQueueForHM;
        RunningHMCalculator runningHMCalculator;
        float lastPositiveBW;
        Estimates& estimates;

    public:
        ControlChannelHandler(int recvPort, int id, int estimateWindowSize, Estimates& estimates) :
            sockfd(-1), bufSize(40), id(id), lastPositiveBW(100), estimates(estimates), 
            evictingQueueForHM(estimateWindowSize),runningHMCalculator(evictingQueueForHM) {
            
        // cout<<"This is control channle contstructor"<<endl;

        // std::cout << "Address of estimatesForPath: " <<id<<" is "<< &estimates << std::endl;
            sockfd = socket(AF_INET, SOCK_DGRAM, 0);
            if (sockfd == -1) {
                perror("Error opening socket");
                exit(EXIT_FAILURE);
            }

            struct sockaddr_in servaddr;
            memset(&servaddr, 0, sizeof(servaddr));
            servaddr.sin_family = AF_INET;
            servaddr.sin_addr.s_addr = htonl(INADDR_ANY);
            servaddr.sin_port = htons(recvPort);

            if (bind(sockfd, (const sockaddr*)&servaddr, sizeof(servaddr)) == -1) {
                perror("Bind failed");
                exit(EXIT_FAILURE);
            }

            cout<<"SOCKET CREATED "<<endl;

            
        }

    

    ~ControlChannelHandler() {
        if (sockfd != -1) {
            close(sockfd);
        }
    }
    };

class Scheduler {
    private:
        Estimates& estimatesFastPath; // primary estimates
        Estimates& estimatesSlowPath; // secondary estimates
     

    public:
        Scheduler(Estimates& fastPath, Estimates& slowPath): estimatesFastPath(fastPath), estimatesSlowPath(slowPath)
        {}
            

        Estimates& getEstimatesFastPath() {
            // cout<<"In getEStFASt "<<endl;
            // cout<<estimatesFastPath.isColdStartPhaseRTT()<<endl;
            return estimatesFastPath;
        }
        Estimates& getEstimatesSlowPath() {
            // cout<<"In getEStSlow "<<endl;
            // cout<<estimatesSlowPath.isColdStartPhaseRTT()<<endl;
            return estimatesSlowPath;
        }

        int getSchedule() {
           
            float fastPathRTT = getEstimatesFastPath().getRTT();    
            float slowPathRTT = getEstimatesSlowPath().getRTT();
     
            std::cout << "0th path RTT: " << fastPathRTT << std::endl;
            std::cout << "1st path RTT: " << slowPathRTT << std::endl;

            if (fastPathRTT <= slowPathRTT) {
               return 0;
            } 
            else {
               return 1;
            }

        }
        
};
