import time

class SimulatedSDL:
    def __init__(self):
        # Tabela de "Recently Changed Parameters" (para DCD)
        # Chave: Cell_ID, Valor: {param: value, timestamp: t, xapp: name}
        self.recent_changes = {} 
        
        # Tabela de "Parameter Groups" (para ICD)
        # Parâmetros que afetam a mesma função (ex: Handover)
        self.param_groups = {
            "HANDOVER_CONTROL": ["CIO", "TTT", "Hysteresis", "ElectricalTilt"]
        }

    def log_change(self, cell_id, param, value, xapp_name):
        timestamp = time.time()
        if cell_id not in self.recent_changes:
            self.recent_changes[cell_id] = []
        
        # Adiciona log
        self.recent_changes[cell_id].append({
            "param": param, "val": value, "xapp": xapp_name, "time": timestamp
        })
        
        # Limpa logs antigos (> 10 segundos) para não encher a memória
        self.recent_changes[cell_id] = [
            entry for entry in self.recent_changes[cell_id] 
            if entry["time"] > (timestamp - 10)
        ]

    def get_recent_logs(self, cell_id):
        return self.recent_changes.get(cell_id, [])

    def detect_kpi_degradation(self, kpis):
        # Lógica ImCD (Implicit): Se Throughput cair muito ou RLF subir
        # kpis = {'throughput': 80.0, 'rlf_rate': 0.05}
        if kpis.get('throughput', 100) < 40.0: 
            return True
        if kpis.get('rlf_rate', 0) > 0.15:
            return True
        return False
