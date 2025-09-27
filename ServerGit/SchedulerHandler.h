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
        std::atomic<float> BW{0.0F};
        std::atomic<bool> coldStartPhaseRTT{true};
        std::atomic<bool> coldStartPhaseBW{true};
        std::atomic<bool> isChannelDown{false};

    public:
        bool isColdStartPhaseRTT() const {
            return coldStartPhaseRTT.load();
        }

        bool isColdStartPhaseBW() const {
            return coldStartPhaseBW.load();
        }

        float getRTT() const {
            return RTT.load();
        }

        float getBW() const {
            return BW.load();
        }

        bool getChannelStatus() const {
            return isChannelDown.load();
        }

        void setColdStartPhaseRTT(bool state) {
            coldStartPhaseRTT.store(state);
        }

        void setColdStartPhaseBW(bool state) {
            coldStartPhaseBW.store(state);
        }

        void setRTT(float currentRTT) {
            RTT.store(currentRTT);
        }

        void setBW(float currentBW) {
            BW.store(currentBW);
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

/////////////////////////////////Control channel UDP////////////////////////////////////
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

    void recvStats() {
        float bandwidth = lastPositiveBW;
        //cout<<"I am receiving stats"<<endl;
        while (true) {
            char buf[bufSize];
            struct sockaddr_in cliaddr;
            socklen_t len = sizeof(cliaddr);
            ssize_t n = recvfrom(sockfd, buf, bufSize, MSG_WAITALL, (struct sockaddr*)&cliaddr, &len);
            if (n > 0) {
                long recvTimestamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                std::string receivedStats(buf, n);
                std::vector<std::string> splitStats;
                size_t pos = 0;
                std::string delimiter = "_";
                while ((pos = receivedStats.find(delimiter)) != std::string::npos) {
                    splitStats.push_back(receivedStats.substr(0, pos));
                    receivedStats.erase(0, pos + delimiter.length());
                }
                splitStats.push_back(receivedStats);

                float completionTime = (recvTimestamp - std::stol(splitStats[1])); // in ms
                std::ofstream file("tput_bus.txt", std::ios_base::app);
                if (file.is_open()) {
                    file << id << " [RTT(ms)_FS(bits)_CT(ms)] " << estimates.getRTT() << " " << (std::stoi(splitStats[0]) * 8) << " " << completionTime << "\n";
                    file.close();
                }
                if (completionTime < 0) {
                    bandwidth = lastPositiveBW;
                } else {
                    bandwidth = (std::stoi(splitStats[0]) * 8) / completionTime;
                    lastPositiveBW = bandwidth;
                }

                if (evictingQueueForHM.size() < evictingQueueForHM.maxSize()) {
                    evictingQueueForHM.add(bandwidth);
                } else {
                    if (estimates.isColdStartPhaseBW()) {
                        float bwHM = runningHMCalculator.getHM();
                        estimates.setColdStartPhaseBW (false);
                        cout<<"The COLD START of the BW is set to false "<<endl;
                        estimates.setBW(bwHM);
                    } else {
                        float bwHM = runningHMCalculator.getUpdatedHM(bandwidth);
                        evictingQueueForHM.add(bandwidth);
                        estimates.setBW(bwHM);
                        std::cout << id << " Current BW (Kbps): " << bandwidth << ", BW HM (Kbps): " << bwHM << " Chunk completion time (ms): " << completionTime << std::endl;
                    }
                }
            }
        }
    }

    void run() {
        recvStats();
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
        std::unordered_map<int, float> FGQPToQualityHashmap;
        std::unordered_map<int, float> BGQPToQualityHashmap;
        float lastStreamedSegQuality = 0;
        int numberOfShiftedTilesInLastSegment = 0;
        float qpFilesizeDelta = 1.2F; // delta times in filesize on changing QP
        float alpha1 = 1.0F; // 0.4F;
        float alpha2 = 1.0F; // 0.1F;
        float alpha3 = 1.0F; // 0.1F;
        float alpha4; // = 0.6F; // using max quality as max bitrate is used by prior works
        float alpha5 = 0.1F;
        float delta = 0.042F; // for 24 fps to treated as delta+tolerable limit rather than harsh 40ms of 25 fps
        float beta1 = 0.6F;
        float beta2 = 0.4F;
        float mu1 = 1.0F;
        float mu2 = 1.0F;
        int totalTiles = 16;
        float playtime = 0.160F; // 160ms for 4 frames at 25 fps

    public:
        Scheduler(Estimates& fastPath, Estimates& slowPath): estimatesFastPath(fastPath), estimatesSlowPath(slowPath){
        
            //cout<<"this is scheduler constructor "<<endl;
            //std::cout << "Address of estimatesForPrimaryPath: " << &estimatesFastPath << std::endl;
            //std::cout << "Address of estimatesForSecondaryPath: " << &estimatesSlowPath << std::endl;
            int qp = 24; // qp 24, 27, 30, 33, 36, 39
            for (int q = 6; q >= 1; q--) {
                BGQPToQualityHashmap[qp] = q * 0.167F; // assigns weight of 1/6 to normalize 6 quality levels
                qp += 3;
            }

            qp = 24; // qp 24, 27, 30, 33
            for (int q = 4; q >= 1; q--) {
                FGQPToQualityHashmap[qp] = q * 0.25F; // assigns weight of 1/4 to normalize 4 quality levels
                qp += 3;
            }
        }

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

        float getCompletionTime(int totalFileSize, float bandwidth, float rtt) {
            // returns the completion of the given segment or tiles
            return (rtt / (1000 * 2)) + (totalFileSize / bandwidth);
        }

        std::vector<float> getQualities(int numFGTiles, int FGTilesQP, int numBGTiles, int BGTilesQP, int numShiftedTiles, float FGCompletionTime, float BGCompletionTime, int lastRenderedBG) {
            // lastRenderedBG is 0 for current seg, 1 for previous seg, and so on
            float qualityFG = (this->beta1 * (numFGTiles + numShiftedTiles) * this->FGQPToQualityHashmap[FGTilesQP]);
            float qualityBG;

            if ((BGCompletionTime - FGCompletionTime) <= (this->delta)) { // indicator function
                qualityBG = (this->beta2 * ((numBGTiles - numShiftedTiles) * this->BGQPToQualityHashmap[BGTilesQP]));
            } else {
                qualityBG = -this->alpha4;
            }
            return { qualityFG, qualityBG };
        }

        float getInterSegQualitySwitch(float currentSegQuality) {
            return std::abs(currentSegQuality - this->lastStreamedSegQuality);
        }

        float getIntraSegQualitySwitch(float FGQuality, float BGQuality) {
            return std::abs((this->mu1 * FGQuality) - (this->mu2 * BGQuality));
        }

        float getStall(float FGCompletionTime, float BGCompletionTime, bool areAllBGTilesShifted) {
            if (areAllBGTilesShifted) { // indicator function to check if all BG tiles are shifted to FG
                return std::max(FGCompletionTime - this->playtime - this->delta, 0.0F);
            } else {
                return std::max(std::max(FGCompletionTime, BGCompletionTime) - this->playtime - this->delta, 0.0F);
            }
        }

        int getShifts(int numberOfCurrentShiftedTiles) {
            return std::abs(this->numberOfShiftedTilesInLastSegment - numberOfCurrentShiftedTiles);
        }

        float getQoE(int numFGTiles, int FGTilesQP, int numBGTiles, int BGTilesQP, int numShiftedTiles, float FGCompletionTime, float BGCompletionTime, int lastRenderedBG) {
            std::vector<float> qualities = this->getQualities(numFGTiles, FGTilesQP, numBGTiles, BGTilesQP, numShiftedTiles, FGCompletionTime, BGCompletionTime, lastRenderedBG);
            float FGQuality = qualities[0];
            float BGQuality = qualities[1];
            return (this->alpha1 * (FGQuality + BGQuality)) - (this->alpha2 * this->getIntraSegQualitySwitch(FGQuality, BGQuality)) - (this->alpha3 * this->getInterSegQualitySwitch(FGQuality + BGQuality)) - (this->alpha4 * this->getStall(FGCompletionTime, BGCompletionTime, numShiftedTiles == numBGTiles)) - (this->alpha5 * this->getShifts(numShiftedTiles));
        }
        
        std::string getOptimalSetting(float FGTilesCompletionTime, int numFGTiles, int numBGTiles, int eachFGTileSize, int eachBGTileSize, float FGPathRTT, float BGPathRTT, float FGPathBandwidth, float BGPathBandwidth) {
            float BGTilesCompletionTime = this->getCompletionTime(numBGTiles * eachBGTileSize, BGPathBandwidth, BGPathRTT);

            int fgQP = 24; 
            int bgQP = 24;
            std::vector<float> qoes;      // 4 (tiles shifts) x 6 (BG qp levels) x 4 (FG qp levels) = 96
            std::vector<std::string> settings; // settings kept for tiles for qoes calculations. Format "numShiftedTiles_fgQP_bgQP".

            // Finds QoE for sending tiles without doing anything
            qoes.push_back(this->getQoE(numFGTiles, fgQP, numBGTiles, bgQP, 0, FGTilesCompletionTime, BGTilesCompletionTime, 0));
            settings.push_back("0_24_24");

            int newEachFGTileSize = eachFGTileSize; 
            int newEachBGTileSize = eachBGTileSize;

            // Creating a hashmap to look for the best filesize for a quality
            std::unordered_map<int, int> FGQPFilesizeMap;
            std::unordered_map<int, int> BGQPFilesizeMap;
            for (int i = 0; i < 4; i++) {
                FGQPFilesizeMap[fgQP + (i * 3)] = newEachFGTileSize;
                newEachFGTileSize = static_cast<int>(newEachFGTileSize - (((this->qpFilesizeDelta - 1) / this->totalTiles) * newEachFGTileSize));
            }

            for (int i = 0; i < 6; i++) {
                BGQPFilesizeMap[bgQP + (i * 3)] = newEachBGTileSize;
                newEachBGTileSize = static_cast<int>(newEachBGTileSize - (((this->qpFilesizeDelta - 1) / this->totalTiles) * newEachBGTileSize));
            }

            while (true) {
                for (int o = 1; o < numBGTiles; o++) {
                    if ((o == numBGTiles) && (bgQP != fgQP)) {
                        break;
                    } else {
                        float FGTilesCompletionTime = this->getCompletionTime((numFGTiles * FGQPFilesizeMap[fgQP]) + (o * BGQPFilesizeMap[fgQP]), FGPathBandwidth, FGPathRTT);
                        float BGTilesCompletionTime = this->getCompletionTime((numBGTiles - o) * BGQPFilesizeMap[bgQP], BGPathBandwidth, BGPathRTT);
                        qoes.push_back(this->getQoE(numFGTiles, fgQP, numBGTiles, bgQP, o, FGTilesCompletionTime, BGTilesCompletionTime, 0));
                        settings.push_back(std::to_string(o) + "_" + std::to_string(fgQP) + "_" + std::to_string(bgQP));
                    }
                }
                if (bgQP < 39) {     
                    bgQP += 3;      
                    continue;
                }
                if (fgQP < 33) {    
                    fgQP += 3;      
                    bgQP = fgQP;    
                }
                if (fgQP == 33 & bgQP == 39) {
                    break;
                }
            }
            float max = *std::max_element(qoes.begin(), qoes.end());
            return settings[std::distance(qoes.begin(), std::find(qoes.begin(), qoes.end(), max))];
        }

        std::string getSchedule(std::string infoString) {
            // infoString = "numTilesInFG_FGTilesFileSize_numTilesInBG_BGTilesFileSize"
            // outputString = "pathToSendFGTiles_numShiftedTiles_FGQP_BGQP"

            //cout<<"we are in getSchedule method and this is the inputString "<<infoString<<endl;
            std::vector<std::string> splits;
            std::string delimiter = "_";
            size_t start = 0;
            size_t end = infoString.find(delimiter);

            // Split the string by the delimiter
            while (end != std::string::npos) {
                splits.push_back(infoString.substr(start, end - start));
                start = end + delimiter.length();
                end = infoString.find(delimiter, start);
            }
            splits.push_back(infoString.substr(start));

            // Check if we have the expected number of parts
            if (splits.size() != 4) {
                std::cerr << "Error: Expected 4 parts in the input string, but got " << splits.size() << std::endl;
                throw std::runtime_error("Invalid input string format");
            }

            // Extract and convert the parts
            std::string numFGTiles = splits[0];
            int FGTilesFilesize = 0;
            int BGTilesFilesize = 0;
            std::string numBGTiles = splits[2];

            try {
                FGTilesFilesize = std::stoi(splits[1]);
                BGTilesFilesize = std::stoi(splits[3]);
            } catch (const std::invalid_argument& e) {
                std::cerr << "Error: Invalid argument in input string: " << e.what() << std::endl;
                throw;
            } catch (const std::out_of_range& e) {
                std::cerr << "Error: Out of range error in input string: " << e.what() << std::endl;
                throw;
            }

            std::string optimalSetting = "";

            float fastPathRTT = getEstimatesFastPath().getRTT();    
            float slowPathRTT = getEstimatesSlowPath().getRTT();
            float fastPathBW = getEstimatesFastPath().getBW();
            float slowPathBW = getEstimatesSlowPath().getBW();
            
            std::cout << "Fast path RTT: " << fastPathRTT << std::endl;
            std::cout << "Slow path RTT: " << slowPathRTT << std::endl;
            std::cout << "Fast path BW: " << fastPathBW << std::endl;
            std::cout << "Slow path BW: " << slowPathBW << std::endl;

            this->alpha4 = (std::stoi(numFGTiles) * 0.25F) + (std::stoi(numBGTiles) * 0.167F); 

            float sctPrimary = this->getCompletionTime(FGTilesFilesize, fastPathBW, fastPathRTT);   
            float sctSecondary = this->getCompletionTime(FGTilesFilesize, slowPathBW, slowPathRTT);  
            
            int sizeOfEachFGTile = FGTilesFilesize / std::stoi(numFGTiles);
            int sizeOfEachBGTile = BGTilesFilesize / std::stoi(numBGTiles);
            
            if (sctPrimary < sctSecondary) {
                optimalSetting = "0_" + this->getOptimalSetting(sctPrimary, std::stoi(numFGTiles), std::stoi(numBGTiles), sizeOfEachFGTile, sizeOfEachBGTile, fastPathRTT, slowPathRTT, fastPathBW, slowPathBW);
            } else {
                optimalSetting = "1_" + this->getOptimalSetting(sctSecondary, std::stoi(numFGTiles), std::stoi(numBGTiles), sizeOfEachFGTile, sizeOfEachBGTile, slowPathRTT, fastPathRTT, slowPathBW, fastPathBW);
            }
            
            std::string tempOptSetting=optimalSetting;
            std::vector<std::string> split;
            size_t pos = 0;
            std::string token;
            while ((pos = tempOptSetting.find('_')) != std::string::npos) {
                token = tempOptSetting.substr(0, pos);
                split.push_back(token);
            tempOptSetting.erase(0, pos + 1);
            }

            split.push_back(tempOptSetting);

            if (split.size() != 4) {
                std::cerr << "Error: Expected 4 parts in the optimal setting string, but got " << split.size() << std::endl;
                throw std::runtime_error("Invalid optimal setting string format");
            }

            std::cout << "Optimal setting split parts: ";
            for (const auto& part : split) {
                std::cout << part << " ";
            }
            std::cout << std::endl;

            float qualityFG = 0;
            float qualityBG = 0;
            try {
                qualityFG = this->beta1 * (std::stoi(numFGTiles) + std::stoi(split[1])) * this->FGQPToQualityHashmap.at(std::stoi(split[2]));
                qualityBG = this->beta2 * (std::stoi(numBGTiles) - std::stoi(split[1])) * this->BGQPToQualityHashmap.at(std::stoi(split[3]));
            } catch (const std::out_of_range& e) {
                std::cerr << "Error: Out of range exception when accessing FGQPToQualityHashmap or BGQPToQualityHashmap: " << e.what() << std::endl;
                throw;
            } catch (const std::invalid_argument& e) {
                std::cerr << "Error: Invalid argument when converting split parts to integers: " << e.what() << std::endl;
                throw;
            }

            this->lastStreamedSegQuality = qualityFG + qualityBG;
            this->numberOfShiftedTilesInLastSegment = std::stoi(split[1]);

            //cout<<"working till here"<<endl;
            return optimalSetting;
        }
};
