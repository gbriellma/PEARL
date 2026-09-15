import paho.mqtt.client as mqtt

# O que fazer quando receber uma mensagem
def ao_receber_mensagem(client, userdata, msg):
    print(f"Alerta recebido no tópico {msg.topic}: {msg.payload.decode()}")

# Configuração do Cliente
cliente = mqtt.Client()
cliente.on_message = ao_receber_mensagem

# Conecta ao Broker local (o próprio Rasp) e assina o tópico
cliente.connect("localhost", 1883, 60)
cliente.subscribe("sbesc/pearl/sensor_1")

print("Backend MQTT aguardando inferências...")
cliente.loop_forever()
