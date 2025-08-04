#include <WiFi.h>
#include <HTTPClient.h>
#include <LovyanGFX.hpp>
#include <Wire.h>
#include <algorithm> // For std::max
#include <vector>    // For std::vector
#include <string>    // For std::string (used by String class)

#include "pins_config.h"
#include "LovyanGFX_Driver.h" // Contains display configuration

LGFX gfx;

// UI Colors
#define BG_COLOR        TFT_BLACK
#define USER_TEXT_COLOR TFT_GREEN   // User questions are now GREEN
#define AI_TEXT_COLOR   TFT_BLUE    // AI responses are now BLUE
#define STATUS_TEXT_COLOR TFT_WHITE // For general status messages
// USER_BUBBLE_COLOR removed as bubbles are no longer used.

// Text Sizes
#define CHAT_TEXT_SIZE  2 // Standard text size for chat messages
#define JOKE_TEXT_SIZE  3 // Larger text size for jokes
#define STATUS_FONT_SIZE 3 // Standard text size for status messages


// Replace with your WiFi network name and password
const char* ssid = "xxxxxxxxxxx";
const char* password = "xxxxxxxxxxxx";


// Replace with your Local AI API URL (Ollama or similar)
const char* invoke_url = "http://xxxxxxxxxx:11434/api/generate";

// Joke feature variables
unsigned long lastJokeTime = 0;
const unsigned long JOKE_INTERVAL_MS = 1 * 60 * 1000; // 1 minute in milliseconds
std::vector<String> jokeHistory;
const int MAX_JOKE_HISTORY = 5; // Stores the last 5 jokes to avoid immediate repetition
const int MAX_JOKE_RETRIES = 3; // Max attempts to get a unique joke from AI

// I2C command for IO expander (backlight control)
void sendI2CCommand(uint8_t cmd) {
  Wire.beginTransmission(0x30);
  Wire.write(cmd);
  Wire.endTransmission();
}

// Resets GT911 touch controller
void resetGT911() {
  pinMode(1, OUTPUT);
  digitalWrite(1, LOW);
  delay(20);
  digitalWrite(1, HIGH);
  delay(100);
  pinMode(1, INPUT); // Floating input
}

// Displays a chat message
// y_pos: The Y coordinate to start drawing the message
// isUser: true for user messages (right-aligned), false for AI (left-aligned)
// textSize: The font size to use for this specific message
void displayChatMessage(const char* sender_icon, const char* message, int y_pos, bool isUser, int textSize) {
  gfx.startWrite();
  
  gfx.setTextSize(textSize); // Use provided text size
  gfx.setTextWrap(true); // Enable text wrapping

  uint16_t text_color;

  if (isUser) {
    text_color = USER_TEXT_COLOR;
  } else {
    text_color = AI_TEXT_COLOR;
  }

  // Calculate actual text dimensions with wrapping using the specified textSize
  int horizontal_margin = 20; // Margin from left/right screen edges
  int max_text_block_width = gfx.width() - (horizontal_margin * 2); 
  
  int current_line_width = 0;
  int lines_count = 1;
  int max_wrapped_line_width = 0;
  
  // Temporarily set text size to calculate icon width correctly
  gfx.setTextSize(CHAT_TEXT_SIZE); // Icon size is always standard chat text size
  int icon_display_width = gfx.textWidth(sender_icon);
  int icon_text_spacing = 5;

  // Revert to message text size for message width calculation
  gfx.setTextSize(textSize); 

  // Adjust max text block width to account for icon and its spacing
  max_text_block_width -= (icon_display_width + icon_text_spacing);

  for (int i = 0; i < strlen(message); ++i) {
    char c = message[i];
    int char_width = gfx.textWidth(&c);

    if (current_line_width + char_width > max_text_block_width) {
      lines_count++;
      max_wrapped_line_width = std::max(max_wrapped_line_width, current_line_width);
      current_line_width = char_width;
    } else {
      current_line_width += char_width;
    }
  }
  max_wrapped_line_width = std::max(max_wrapped_line_width, current_line_width);

  int actual_text_height = lines_count * gfx.fontHeight();

  // Determine text block dimensions and position
  int text_block_width = max_wrapped_line_width + icon_display_width + icon_text_spacing;
  int text_block_height = actual_text_height;

  int text_x_offset;
  if (isUser) {
    // Right-align user messages
    text_x_offset = gfx.width() - text_block_width - horizontal_margin;
  } else {
    // Left-align AI messages
    text_x_offset = horizontal_margin;
  }

  // Clear the area where the text will be drawn
  gfx.fillRect(text_x_offset - 5, y_pos - 5, text_block_width + 10, text_block_height + 10, BG_COLOR);

  // Draw icon and text
  int icon_start_x;
  int message_start_x;

  icon_start_x = text_x_offset;
  message_start_x = icon_start_x + icon_display_width + icon_text_spacing;

  // Draw icon (always with CHAT_TEXT_SIZE)
  gfx.setTextSize(CHAT_TEXT_SIZE); // Ensure icon is drawn with standard chat text size
  gfx.setTextColor(STATUS_TEXT_COLOR);
  gfx.setCursor(icon_start_x, y_pos);
  gfx.print(sender_icon);

  // Draw the actual message text (with specified textSize)
  gfx.setTextSize(textSize); // Revert to message's desired text size
  gfx.setTextColor(text_color);
  gfx.setCursor(message_start_x, y_pos);
  gfx.print(message);
  
  gfx.setTextWrap(false);
  gfx.endWrite();
}

// Displays a centered status message
void displayStatusMessage(const char* message, int y_pos) {
  gfx.startWrite();
  // Clear the area where the message will be drawn to prevent ghosting
  gfx.fillRect(0, y_pos - gfx.fontHeight(STATUS_FONT_SIZE), gfx.width(), gfx.fontHeight(STATUS_FONT_SIZE) * 2, BG_COLOR); 
  gfx.setTextColor(STATUS_TEXT_COLOR);
  gfx.setTextSize(STATUS_FONT_SIZE); // Use defined status font size
  gfx.setCursor((gfx.width() - gfx.textWidth(message)) / 2, y_pos); // Center text
  gfx.print(message);
  gfx.endWrite();
}

void setup() {
  Serial.begin(115200);
  Serial.println("CrowPanel 7\" v1.2 Init Start");

  Wire.begin(15, 16); // SDA = GPIO15, SCL = GPIO16
  delay(100);

  // Initialize backlight
  for (int i = 0; i < 5; ++i) {
    sendI2CCommand(0x10); // Command to turn on backlight
    delay(100);
  }
  Serial.println("Backlight ON");

  resetGT911();
  Serial.println("GT911 Reset OK");

  gfx.init();
  gfx.setRotation(0);
  gfx.fillScreen(BG_COLOR); // Clear screen initially
  Serial.println("Hello :) Display OK");

  // Display "Hello :)"
  displayStatusMessage("Hello :)", 200);
  delay(3000);

  // Connect to WiFi
  displayStatusMessage("Connecting to WiFi...", 200);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected to WiFi");

  displayStatusMessage("Connected to WiFi", 200);
  delay(1000);

  // Additional welcome messages
  gfx.fillScreen(TFT_BLACK); // Clear screen for the next message
  gfx.setTextColor(TFT_GREEN); // Welcome messages are green
  gfx.setTextSize(STATUS_FONT_SIZE); // Use status font size for welcome messages
  gfx.setCursor(100, 200);
  gfx.print("Welcome back, boss.");
  delay(3500);
  
  gfx.fillScreen(TFT_BLACK); // Clear screen
  gfx.setTextColor(TFT_GREEN);
  gfx.setTextSize(STATUS_FONT_SIZE);
  gfx.setCursor(100, 200);
  gfx.print("Systems online,");
  delay(500);
  gfx.setCursor(100, 230);
  gfx.print("tools ready,");
  delay(500);
  gfx.setCursor(100, 260);
  gfx.print("sarcasm module 12% activated.");
  delay(3500);
  
  gfx.fillScreen(TFT_BLACK); // Clear screen
  gfx.setTextColor(TFT_GREEN);
  gfx.setTextSize(STATUS_FONT_SIZE);
  gfx.setCursor(100, 200);
  gfx.print("How can I help you?");
  delay(4500);

  // --- Initial AI interaction block ---
  if (WiFi.status() == WL_CONNECTED) {
    // Clear screen for the initial AI interaction
    gfx.fillScreen(BG_COLOR);

    String userQuestion = "Why is the sky blue?";
    // Display user's initial question
    int current_y_offset = 10; // Starting Y position for the first message
    // User question is green and right-aligned
    displayChatMessage("YOU > ", userQuestion.c_str(), current_y_offset, true, CHAT_TEXT_SIZE); 

    // Calculate height of the user message to position the next element
    // This calculation is duplicated from displayChatMessage to get height for positioning.
    // Use CHAT_TEXT_SIZE for this calculation as it's the size of the user message.
    gfx.setTextSize(CHAT_TEXT_SIZE); 
    gfx.setTextWrap(true);
    int user_message_lines = 1;
    int horizontal_margin = 20;
    int icon_display_width_user = gfx.textWidth("YOU > ");
    int icon_text_spacing_user = 5;
    int max_text_block_width_user = gfx.width() - (horizontal_margin * 2) - (icon_display_width_user + icon_text_spacing_user); 
    int current_line_width_user = 0;
    for (int i = 0; i < userQuestion.length(); ++i) {
        char c = userQuestion[i];
        int char_width = gfx.textWidth(&c);
        if (current_line_width_user + char_width > max_text_block_width_user) {
            user_message_lines++;
            current_line_width_user = char_width;
        } else {
            current_line_width_user += char_width;
        }
    }
    int user_message_height = user_message_lines * gfx.fontHeight();
    int user_message_total_height = user_message_height + 10; // Text height + a little spacing.

    current_y_offset += user_message_total_height + 20; // Move Y down for next element + spacing

    // Display "AI assistant is thinking..."
    displayStatusMessage("AI assistant is thinking...", current_y_offset);
    delay(1000); // Give some time to read "AI is thinking..."

    HTTPClient http;
    http.begin(invoke_url);
    http.setTimeout(20000); // 20-second timeout
    http.addHeader("Content-Type", "application/json");

    String httpRequestData = "{\"model\": \"smollm2:135m\", \"prompt\": \"" + userQuestion + "\", \"stream\": false}";

    Serial.println("Sending initial AI question request...");
    int httpResponseCode = http.POST(httpRequestData);
    Serial.println("Initial AI Response Code: " + String(httpResponseCode));

    // Clear "AI is thinking..." message and any previous content for a clean display of response
    gfx.fillScreen(BG_COLOR); 
    
    if (httpResponseCode > 0) {
      String response = http.getString();
      Serial.println("Local oLLAMA answer for initial query received.");

      int contentStart = response.indexOf("\"response\":\"") + 11;
      int contentEnd = response.indexOf("\",\"done\"", contentStart);

      if (contentStart > 10 && contentEnd > contentStart) {
        String content = response.substring(contentStart, contentEnd);
        content.replace("\\n", " "); // Replace newlines with spaces
        content.replace("\\\"", "\""); // Handle escaped quotes

        Serial.println("Initial AI Answer: " + content);

        // Re-display user question as screen was cleared for "AI is thinking..."
        current_y_offset = 10; // Start of user question
        displayChatMessage("YOU > ", userQuestion.c_str(), current_y_offset, true, CHAT_TEXT_SIZE);
        current_y_offset += user_message_total_height + 20; // Position for AI answer

        // AI response is blue and left-aligned
        displayChatMessage("AI assistant > ", content.c_str(), current_y_offset, false, CHAT_TEXT_SIZE);
        delay(10000); // Keep answer on screen for 10 seconds

      } else {
        Serial.println("Could not parse initial AI response: 'response' field not found or malformed.");
        Serial.println("Full response: " + response);
        displayStatusMessage("Error: AI response parse failed.", gfx.height() / 2);
        delay(5000);
      }
    } else {
      Serial.println("Error sending initial POST: " + String(httpResponseCode));
      displayStatusMessage("Error: AI request failed.", gfx.height() / 2);
      delay(5000);
    }

    http.end(); // Close connection
  } else {
    Serial.println("WiFi not connected for initial AI request.");
    displayStatusMessage("WiFi not connected. Cannot fetch AI response.", gfx.height() / 2);
    delay(5000);
  }

  // After initial AI interaction, display the "How can I help you?" message
  gfx.fillScreen(BG_COLOR); // Clear screen before displaying final idle message
  displayStatusMessage("How can I help you?", gfx.height() / 2);
  // No delay here, so it persists until the joke interval triggers.

  // Initialize lastJokeTime after the initial setup sequence
  lastJokeTime = millis();
}

void loop() {
  Serial.println("Loop running. Current millis: " + String(millis()));
  Serial.println("Time since last joke: " + String(millis() - lastJokeTime) + "ms");
  Serial.println("Next joke in: " + String((long)JOKE_INTERVAL_MS - (millis() - lastJokeTime)) + "ms");

  // Check if it's time to tell a joke
  if (millis() - lastJokeTime >= JOKE_INTERVAL_MS) {
    Serial.println("Joke interval reached. Attempting to fetch joke.");
    lastJokeTime = millis(); // Reset timer

    // Clear screen for the new interaction
    gfx.fillScreen(BG_COLOR);

    // Display bored message
    displayStatusMessage("Hey boss, I'm a bit bored.", gfx.height() / 2 - 50);
    delay(2000);

    // Display fetching joke message
    displayStatusMessage("Fetching a joke...", gfx.height() / 2 + 50);
    delay(1000);

    // Clear status messages before displaying joke
    gfx.fillScreen(BG_COLOR);

    String jokeContent = "";
    bool uniqueJokeFound = false;

    // Attempt to get a unique joke
    for (int i = 0; i < MAX_JOKE_RETRIES; ++i) {
      if (WiFi.status() == WL_CONNECTED) {
        HTTPClient http;
        http.begin(invoke_url);
        http.setTimeout(20000); // 20-second timeout
        http.addHeader("Content-Type", "application/json");

        // Request a short, clean, and funny joke. No length constraint.
        String jokePrompt = "Tell me a short, clean, and funny joke.";
        String httpRequestData = "{\"model\": \"smollm2:135m\", \"prompt\": \"" + jokePrompt + "\", \"stream\": false}";

        Serial.println("Sending joke request...");
        int httpResponseCode = http.POST(httpRequestData);
        Serial.println("HTTP Response Code: " + String(httpResponseCode));

        if (httpResponseCode > 0) {
          String response = http.getString();
          Serial.println("Local oLLAMA answer received.");

          // Extract response content from JSON. No explicit length truncation here.
          int contentStart = response.indexOf("\"response\":\"") + 11;
          int contentEnd = response.indexOf("\",\"done\"", contentStart);

          if (contentStart > 10 && contentEnd > contentStart) {
            String receivedJoke = response.substring(contentStart, contentEnd);
            receivedJoke.replace("\\n", " "); // Replace newlines with spaces
            receivedJoke.replace("\\\"", "\""); // Handle escaped quotes

            // Check if joke is already in history
            bool isDuplicate = false;
            for (const String& oldJoke : jokeHistory) {
              if (oldJoke.equals(receivedJoke)) {
                isDuplicate = true;
                break;
              }
            }

            if (!isDuplicate) {
              jokeContent = receivedJoke;
              uniqueJokeFound = true;
              // Add to history and manage size
              jokeHistory.push_back(jokeContent);
              if (jokeHistory.size() > MAX_JOKE_HISTORY) {
                jokeHistory.erase(jokeHistory.begin()); // Remove oldest joke
              }
              Serial.println("Unique joke found: " + jokeContent);
              break; // Found a unique joke, exit retry loop
            } else {
              Serial.println("Duplicate joke received, retrying...");
            }
          } else {
            Serial.println("Could not parse joke response: 'response' field not found or malformed.");
            Serial.println("Full response: " + response); // Print full response for debugging
          }
        } else {
          Serial.println("Error sending joke POST: " + String(httpResponseCode));
        }
        http.end(); // Close connection
      } else {
        Serial.println("WiFi not connected for joke request. Skipping joke.");
        break; // Cannot fetch joke without WiFi
      }
      delay(1000); // Small delay before retrying joke request
    }

    if (uniqueJokeFound) {
      // Display "Do you know this joke?"
      Serial.println("Do you know this joke?");
      displayStatusMessage("Do you know this joke?", 100);
      delay(2000);

      // Display the joke (larger font, AI color, left-aligned)
      Serial.println("Displaying joke: " + jokeContent);
      displayChatMessage("AI assistant > ", jokeContent.c_str(), 150, false, JOKE_TEXT_SIZE); // Use JOKE_TEXT_SIZE
      delay(25000); // Keep joke on screen for 25 seconds

      gfx.fillScreen(BG_COLOR); // Screen goes dark (black) after joke display
      Serial.println("Screen cleared after joke.");

      // Display "Hello boss, how can I help you?"
      displayStatusMessage("Hello boss, how can I help you?", gfx.height() / 2);
      Serial.println("Displayed 'Hello boss, how can I help you?'.");
      // This message will persist until the next joke interval
    } else {
      displayStatusMessage("AI couldn't find a unique joke right now.", gfx.height() / 2);
      Serial.println("AI couldn't find a unique joke.");
      delay(5000); // Display error message for 5 seconds

      gfx.fillScreen(BG_COLOR); // Screen goes dark (black) after error message
      Serial.println("Screen cleared after joke error.");

      // Display "Hello boss, how can I help you?"
      displayStatusMessage("Hello boss, how can I help you?", gfx.height() / 2);
      Serial.println("Displayed 'Hello boss, how can I help you?'.");
      // This message will persist until the next joke interval
    }
  }

  // Main application logic or idle tasks can go here
  delay(1000);  
}
