#include <boost/asio.hpp>
#include <sw/redis++/redis++.h>
#include <iostream>
#include <memory>
#include <string>
#include "UrlEncoder.hpp"
#include <fstream>
#include <sstream>
#include <regex>
/**
 * Extracts the URL from the HTTP GET request string.
 * This function identifies the 'url=' parameter and decodes URL-encoded characters.
 */
std::string extract_url_from_request(const std::string& request) {
    // Find the starting position of the 'url=' parameter
    size_t url_start = request.find("url=");
    if (url_start == std::string::npos) {
        return ""; // Return empty string if parameter is missing
    }

    url_start += 4; // Move index forward by 4 characters (length of "url=")
    
    // Find the end of the URL (usually a space before 'HTTP/1.1')
    size_t url_end = request.find(" ", url_start);
    if (url_end == std::string::npos) {
        url_end = request.length();
    }

    std::string encoded_url = request.substr(url_start, url_end - url_start);
    std::string decoded_url = "";

    // URL Decoding Logic: Convert hex-encoded characters (e.g., %3A -> :)
    for (size_t i = 0; i < encoded_url.length(); ++i) {
        if (encoded_url[i] == '%' && i + 2 < encoded_url.length()) {
            // Extract the two hex digits following the '%'
            std::string hex_value = encoded_url.substr(i + 1, 2);
            // Convert hex string to actual character
            decoded_url += (char)std::strtol(hex_value.c_str(), nullptr, 16);
            i += 2; // Skip the two hex digits
        } else if (encoded_url[i] == '+') {
            // In URL encoding, '+' often represents a space
            decoded_url += ' ';
        } else {
            // Regular character, append as is
            decoded_url += encoded_url[i];
        }
    }

    return decoded_url;
}
std::string read_file(const std::string& file_path) {
    std::ifstream file(file_path);
    if (!file.is_open()) return "<h1>404 Not Found</h1>";

    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}
using boost::asio::ip::tcp;
using namespace sw::redis;

/**
 * Validates if the given string is a properly formatted URL.
 * Checks for basic structure like domain and TLD (e.g., domain.com).
 */
bool is_valid_url(const std::string& url) {
    // Regular expression for basic URL validation
    const std::regex url_pattern(
        R"(^((http|https)://)?([a-zA-Z0-9]+(-[a-zA-Z0-9]+)*\.)+[a-z]{2,}(/.*)?$)"
    );
    return std::regex_match(url, url_pattern);
}
// --- Part 1: The Session Class ---
// Represents a single connection. Inherits from enable_shared_from_this 
// to manage its own lifetime using smart pointers.
class Session : public std::enable_shared_from_this<Session> {
public:
    // Constructor: Ownership of the socket is moved to the session.
    Session(tcp::socket socket, Redis& redis, UrlEncoder& encoder)
        : socket_(std::move(socket)), redis_(redis), encoder_(encoder) {}

    void start() {
        read_request();
    }

private:
    void read_request() {
        // 'self' is a shared_ptr to 'this'. It keeps the object alive 
        // while waiting for the asynchronous read to complete.
        auto self(shared_from_this());
        socket_.async_read_some(boost::asio::buffer(data_, max_length),
            [this, self](boost::system::error_code ec, std::size_t length) {
                if (!ec) {
                    process_request(length);
                }
            });
    }

    void process_request(std::size_t length) {
        std::string request(data_, length);
        std::cout << "--- New Request ---\n" << request << std::endl;

	if (request.find("GET / ") != std::string::npos) {
        std::string html_content = read_file("home.html"); 

        std::string response = 
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: text/html; charset=utf-8\r\n"
            "Content-Length: " + std::to_string(html_content.length()) + "\r\n"
            "Connection: close\r\n"
            "\r\n" + html_content;

        write_response(response);
    }
        // 1. Logic for SHORTENING (e.g., GET /shorten?url=http://google.com)
        if (request.find("GET /shorten?url=") != std::string::npos) {
      std::string long_url = extract_url_from_request(request);       
if (!is_valid_url(long_url)) {
            std::cerr << "[!] Validation Failed: Invalid URL provided -> " << long_url << std::endl;

            // Prepare the Error HTML with auto-redirect to home page
            std::string error_html = R"raw(
                <html>
                <head>
                    <meta http-equiv="refresh" content="4;url=/" />
                    <style>
                        body { font-family: 'Segoe UI', sans-serif; text-align: center; background: #FFF5F5; padding-top: 100px; }
                        .container { display: inline-block; background: white; padding: 40px; border-radius: 15px; box-shadow: 0 10px 25px rgba(0,0,0,0.1); }
                        h1 { color: #C53030; }
                        p { color: #4A5568; }
                    </style>
                </head>
                <body>
                    <div class="container">
                        <h1>Invalid URL!</h1>
                        <p>The address <b>)raw" + long_url + R"raw(</b> does not appear to be valid.</p>
                        <p>Redirecting you back to the home page in 4 seconds...</p>
                    </div>
                </body>
                </html>
            )raw";
std::string response = "HTTP/1.1 200 OK\r\n"
                                   "Content-Type: text/html; charset=utf-8\r\n"
                                   "Content-Length: " + std::to_string(error_html.length()) + "\r\n"
                                   "Connection: close\r\n\r\n" + error_html;

            // Send response and close the session to free memory (clean the pointer)
            auto self(shared_from_this());
            boost::asio::async_write(socket_, boost::asio::buffer(response),
                [this, self](boost::system::error_code ec, std::size_t) {
                    if (!ec) {
                        std::cout << "[DEBUG] Error response sent. Terminating session." << std::endl;
                        socket_.close(); // Explicitly close the socket
                    }
                });
            return; // Exit function to prevent further processing
        }
            size_t url_start = request.find("url=") + 4;
            size_t url_end = request.find(" ", url_start);
             long_url = request.substr(url_start, url_end - url_start);

            // Get a unique ID from Redis and encode it
            long long new_id = redis_.incr("url_counter");
            std::string short_code = encoder_.encode(new_id);

            // Store the mapping in Redis
            redis_.set(short_code, long_url);

            std::string msg = "Success! Short code: " + short_code;
            std::string response = "HTTP/1.1 200 OK\r\n"
                                   "Content-Length: " + std::to_string(msg.length()) + "\r\n"
                                   "Content-Type: text/plain\r\n\r\n" + msg;
            write_response(response);
            return;
        }

        // 2. Logic for REDIRECTING (e.g., GET /1)
        size_t start = request.find("GET /") + 5;
        size_t end = request.find(" ", start);

        if (start != std::string::npos + 5 && end != std::string::npos) {
            std::string short_code = request.substr(start, end - start);
            auto original_url = redis_.get(short_code);

            if (original_url) {
                std::string response = "HTTP/1.1 301 Moved Permanently\r\n"
                                       "Location: " + *original_url + "\r\n"
                                       "Content-Length: 0\r\n\r\n";
                write_response(response);
                return;
            }
        }

        // 3. Fallback: 404 Not Found
        std::string nf = "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nNot Found";
        write_response(nf);
    }

    void write_response(const std::string& response) {
        auto self(shared_from_this());
        boost::asio::async_write(socket_, boost::asio::buffer(response),
            [this, self](boost::system::error_code ec, std::size_t /*length*/) {
                // The shared_ptr 'self' will be destroyed here, 
                // allowing the Session object to be deleted if no other references exist.
            });
    }

    tcp::socket socket_;
    Redis& redis_;
    UrlEncoder& encoder_;
    char data_[1024];
    enum { max_length = 1024 };
};

// --- Part 2: The Server Class ---
// Responsible for accepting new incoming connections.
class Server {
public:
    Server(boost::asio::io_context& io_context, short port, Redis& redis, UrlEncoder& encoder)
        : acceptor_(io_context, tcp::endpoint(tcp::v4(), port)), 
          redis_(redis), encoder_(encoder) {
        do_accept();
    }

private:
    void do_accept() {
        // Acceptor waits for a new connection.
        acceptor_.async_accept(
            [this](boost::system::error_code ec, tcp::socket socket) {
                if (!ec) {
                    // Create a new session and start it. 
                    // Use std::make_shared for efficient memory allocation.
                    std::make_shared<Session>(std::move(socket), redis_, encoder_)->start();
                }
                // Continue listening for the next client.
                do_accept();
            });
    }

    tcp::acceptor acceptor_;
    Redis& redis_;
    UrlEncoder& encoder_;
};


// --- Part 3: Main Entry Point ---
int main() {
    try {
        // The io_context is the core event loop.
        boost::asio::io_context io_context;

        // Establish connection with the Redis server running on Ubuntu.
        auto redis = Redis("tcp://127.0.0.1:6379");
        UrlEncoder encoder;

        std::cout << "TinyURL Server is running on port 8080..." << std::endl;

        // Initialize and start the server.
        Server s(io_context, 8080, redis, encoder);

        // Blocks until all asynchronous operations are finished.
        io_context.run();

    } catch (std::exception& e) {
        std::cerr << "Exception: " << e.what() << std::endl;
    }

    return 0;
}
