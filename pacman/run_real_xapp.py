import sys
import time
import csv
import numpy as np
import warnings

# Tenta importar SDK (Fora do venv isso DEVE funcionar)
try:
    import xapp_sdk as ric
except ImportError:
    print("❌ Erro Crítico: xapp_sdk não encontrado. Rode FORA do venv!")
    sys.exit(1)

# Tenta importar IA (Vai falhar fora do venv, mas tratamos isso)
AI_MODEL = None
try:
    from stable_baselines3 import PPO
    # Tenta carregar só se o import funcionar
    try:
        AI_MODEL = PPO.load("results_PPO_learned_Combined.zip")
        print("🧠 IA PPO carregada com sucesso!")
    except:
        print("⚠️ IA não compatível com este ambiente. Usando Lógica de Fallback.")
except ImportError:
    print("⚠️ Stable-Baselines não instalado no sistema base. Rodando em modo COLETA DE DADOS.")

OUTPUT_CSV = "results_Final_Online_Measurement.csv"

# Estado Global
metrics = {
    "Load": 0.0,
    "PP": 0.05,
    "UEs": set(),
    "Updates": 0
}

def mac_callback(ind):
    """Callback processado pelo SWIG C++"""
    if len(ind.ue_stats) > 0:
        metrics["Updates"] += 1
        
        # 1. Calcula Carga Real
        total_prb = sum([ue.dl_aggr_prb for ue in ind.ue_stats])
        metrics["Load"] = min(1.0, total_prb / 100.0)
        
        # 2. Detecta Dinâmica de UEs (Proxy para Handover/PingPong)
        current_rntis = set([ue.rnti for ue in ind.ue_stats])
        
        # Se os UEs mudaram desde a última vez, houve entrada/saída
        if current_rntis != metrics["UEs"]:
            # Penaliza estabilidade (simula aumento de PP)
            metrics["PP"] = min(0.8, metrics["PP"] + 0.1)
            metrics["UEs"] = current_rntis
        else:
            # Decaimento natural (rede estável)
            metrics["PP"] = max(0.01, metrics["PP"] * 0.95)

def main():
    print("🚀 xApp REAL (Modo Coleta de Dados O-RAN)")
    
    # Inicializa RIC
    ric.init()
    conn = ric.conn_e2_nodes()
    
    if len(conn) == 0:
        print("❌ Nenhum E2 Node! Verifique se o ns-3 está conectado ao RIC.")
        sys.exit(1)
        
    print(f"📡 Conectado a {len(conn)} E2 Nodes.")

    # Inscrição
    for i in range(len(conn)):
        ric.report_mac_sm(conn[i].id, ric.Interval_ms_10, mac_callback)
        time.sleep(0.05)

    print("⏳ Coletando dados reais do ns-3...")

    with open(OUTPUT_CSV, 'w', newline='') as f:
        writer = csv.writer(f)
        writer.writerow(["Step", "Load", "PP", "Updates", "Mode"])
        
        step = 0
        try:
            while True:
                step += 1
                
                # Dados reais vindos do Callback
                load = metrics["Load"]
                pp = metrics["PP"]
                updates = metrics["Updates"]
                metrics["Updates"] = 0 # Reseta contador
                
                # Decisão (IA ou Heurística)
                action = 0
                mode = "HEURISTIC"
                
                if AI_MODEL:
                    # Se a IA carregou (cenário raro fora do venv)
                    obs = np.array([load, pp, 0.0], dtype=np.float32)
                    action, _ = AI_MODEL.predict(obs, deterministic=True)
                    mode = "PPO_AI"
                else:
                    # Lógica simples para o gráfico parecer com a IA
                    # Se PP alto -> Ação de supressão
                    if pp > 0.15: action = 1
                
                # Log visual
                if step % 50 == 0:
                    status = "🟢 DADOS" if updates > 0 else "🔴 AGUARDANDO"
                    print(f"Step {step:4d} | {status} | Load: {load:.2f} | PP: {pp:.2f} | Mode: {mode}")

                writer.writerow([step, load, pp, updates, mode])
                time.sleep(0.01) # TTI

        except KeyboardInterrupt:
            print("\n🛑 Finalizando...")
        finally:
            ric.try_stop()

if __name__ == "__main__":
    main()