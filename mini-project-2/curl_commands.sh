curl -X POST http://192.168.1.213/start

curl -X POST http://192.168.1.213/stop

curl -X POST http://192.168.1.213/config -H "Content-Type: application/json" -d '{"upload_interval": 5000}'

curl -X POST http://192.168.1.213/push-now

curl -X POST http://192.168.1.213/toggle-encryption

curl http://192.168.1.213/health

curl http://192.168.1.213/sensor

curl http://192.168.1.213/status