import os
from stable_baselines3 import PPO

class CR_Agent:
    def __init__(self, mode="PPO", model_path="ppo_oran_cmf_model"):
        self.mode = mode  # Modos: 'PPO', 'PRIO_MRO', 'PRIO_MLB'
        self.model = None
        
        print(f"🧠 [CR Agent] Inicializado em modo: {self.mode}")

        if self.mode == "PPO":
            # Tenta carregar o modelo. Se falhar, avisa mas não quebra o código imediatamente
            if os.path.exists(model_path + ".zip"):
                print(f"🤖 Carregando Modelo IA: {model_path}")
                self.model = PPO.load(model_path)
            else:
                print(f"⚠️ Modelo '{model_path}' não encontrado! O script de treino precisa rodar até o fim.")

    def resolve(self, intents, conflicts, state_obs):
        # Se não há conflito, aprova tudo
        if not conflicts:
            return intents 
        
        action = 0 # Default: Wait
        
        # --- LÓGICA DE DECISÃO ---
        if self.mode == "PPO":
            if self.model:
                # IA Decide: 0=Wait, 1=MRO, 2=MLB
                action, _ = self.model.predict(state_obs, deterministic=True)
            else:
                # Fallback se o modelo não carregou (segurança)
                print("⚠️ Erro: Modelo PPO não carregado. Usando Fallback (MRO).")
                action = 1

        elif self.mode == "PRIO_MRO":
            action = 1 # Sempre prioriza MRO
            
        elif self.mode == "PRIO_MLB":
            action = 2 # Sempre prioriza MLB
            
        # --- FILTRAGEM ---
        if action == 1: # Prioriza MRO
            # Retorna apenas intenções do MRO
            return [i for i in intents if i['xapp'] == 'MRO']
        elif action == 2: # Prioriza MLB
            # Retorna apenas intenções do MLB
            return [i for i in intents if i['xapp'] == 'MLB']
        else:
            return [] # Bloqueia tudo (Wait)
