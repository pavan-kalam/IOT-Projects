# To start the server run the command: python server.py
# To access the server go to the browser and type the displayed IP address with port 8888
# If needed to install the libraries run the command 'pip install Flask==2.3.3 pycryptodome==3.19.0'
from flask import Flask, request, render_template_string
import base64
# Advanced cryptographic library
from Crypto.Cipher import AES   
import json

app = Flask(__name__)

# In-memory storage for team data
team_data = {}

# Encryption configuration matching ESP32 implementation
ENCRYPTION_KEY = b"MySecretKey12345"  # 16 bytes for AES-128

def decrypt_data(encrypted_data):
    """Decrypt AES-128-CBC encrypted data"""
    try:
        # Decode Base64 encoded data to binary format
        ciphertext = base64.b64decode(encrypted_data)
        
        # Prepare Initialization Vector (IV) - 16 bytes of zeros
        # Must match ESP32's IV implementation exactly
        iv = b'\x00' * 16
        
        # Initialize AES cipher with CBC mode (decrypt)
        cipher = AES.new(ENCRYPTION_KEY, AES.MODE_CBC, iv)
        decrypted = cipher.decrypt(ciphertext)
        
        # Remove padding
        decrypted = decrypted.rstrip(b'\x00')
        # Convert binary data to UTF-8 string for JSON parsing
        return decrypted.decode('utf-8')
    except Exception as e:
        print(f"Decryption error: {e}")
        return None

@app.route('/')
def index():
    # Sort team_data by team number
    # Handle non-numeric team numbers gracefully
    # To return HTML page with sensor data table and auto-refresh functionality
    def safe_sort_key(item):
        try:
            return int(item[0])
        except ValueError:
            return 999  # Put non-numeric team numbers at the end
    
    sorted_team_data = dict(sorted(team_data.items(), key=safe_sort_key))
    
    # Debugging print to check the data
    print(sorted_team_data)

    # Return HTML template with embedded CSS and JavaScript
    return render_template_string('''
        <!doctype html>
        <html>
        <head>
            <title>ESP32 Sensor Readings</title>
            <style>
                body {
                    font-family: Arial, sans-serif;
                    background-color: #f4f4f4;
                    text-align: center;
                }
                table {
                    margin-left: auto;
                    margin-right: auto;
                    border-collapse: collapse;
                }
                th, td {
                    border: 1px solid #ddd;
                    padding: 8px;
                }
                th {
                    background-color: #007bff;
                    color: white;
                }
                tr:nth-child(even){background-color: #f2f2f2;}
                tr:hover {background-color: #ddd;}
            </style>
            <script>
                setTimeout(function(){
                    location.reload();
                }, 5000); // Refresh page every 5 seconds
            </script>
        </head>
        <body>
            <h1>ESP32 Sensor Readings</h1>
            <table>
                <tr>
                    <th>Team #</th>
                    <th>Temperature</th>
                    <th>Humidity</th>
                    <th>Timestamp</th>
                    <th>Post Count</th>
                    <th>Encrypted</th>
                </tr>
                {% for team, data in sorted_team_data.items() %}
                    <tr>
                        <td>{{ team }}</td>
                        <td>{{ data.temperature }}°C</td>
                        <td>{{ data.humidity }}%</td>
                        <td>{{ data.timestamp }}</td>
                        <td>{{ data.count }}</td>
                        <td>{{ "Yes" if data.encrypted else "No" }}</td>
                    </tr>
                {% endfor %}
            </table>
        </body>
        </html>
    ''', sorted_team_data=sorted_team_data)

@app.route('/post-data', methods=['POST'])
def receive_data():
    # HTTP POST endpoint for receiving sensor data from ESP32 devices
    # Extract required form data from HTTP POST request
    team_number = request.form['team_number']
    is_encrypted = request.form.get('is_encrypted', 'false').lower() == 'true'
    
    # Get temperature and humidity
    temperature = request.form['temperature']
    humidity = request.form['humidity']
    timestamp = request.form['timestamp']
    
    # Handle encrypted data if encryption is enabled
    if is_encrypted and 'encrypted_data' in request.form:
        encrypted_data = request.form['encrypted_data']
        # Attempt to decrypt the data
        decrypted_json = decrypt_data(encrypted_data)
        
        if decrypted_json:
            try:
                # Parse decrypted JSON
                data = json.loads(decrypted_json)

                # Extract sensor values from decrypted JSON 
                temperature = data.get('temperature', temperature)
                humidity = data.get('humidity', humidity)
                timestamp = data.get('timestamp', timestamp)
                print(f"Decrypted data: {decrypted_json}")
            except json.JSONDecodeError as e:
                print(f"JSON parsing error: {e}")
        else:
            print("Failed to decrypt data, using fallback values")
    
    # Store data
    if team_number not in team_data:
        team_data[team_number] = {
            'temperature': temperature,
            'humidity': humidity,
            'timestamp': timestamp,
            'count': 1,  # Initialize count
            'encrypted': is_encrypted
        }
        print(f"Data from Team {team_number} (encrypted: {is_encrypted})")
        print(f"Temperature: {temperature}°C, Humidity: {humidity}%")
    else:
        # Update existing team data with new readings
        team_data[team_number]['temperature'] = temperature
        team_data[team_number]['humidity'] = humidity
        team_data[team_number]['timestamp'] = timestamp
        team_data[team_number]['count'] += 1  # Increment count
        team_data[team_number]['encrypted'] = is_encrypted
        print(f"Data from Team {team_number} (encrypted: {is_encrypted})")
        print(f"Temperature: {temperature}°C, Humidity: {humidity}%")
    
    return "Data Received"

if __name__ == "__main__":
    app.run(host='0.0.0.0', port=8888)