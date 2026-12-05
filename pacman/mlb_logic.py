class MLB_Logic:
    def __init__(self):
        # Tabela Load -> CIO (dB) [Baseado no Artigo]
        self.cio_table = [
            (0.00, 0.4545, 0.0), (0.4545, 0.5455, 0.5), (0.5455, 0.6364, 1.0),
            (0.6364, 0.7273, 1.5), (0.7273, 0.8182, 2.0), (0.8182, 0.9091, 2.5),
            (0.9091, 2.0000, 3.0)
        ]

    def get_intent(self, cell_id, load_pct):
        intents = []
        
        target_cio = 0.0
        for (min_l, max_l, val) in self.cio_table:
            if min_l <= load_pct < max_l:
                target_cio = val
                break
        
        # Se a carga estiver alta, o MLB quer agir
        if load_pct > 0.45:
            intents.append({
                "xapp": "MLB", "cell": cell_id,
                "param": "CIO", "value": target_cio,
                "reason": f"High Load ({load_pct:.2f})"
            })
            
        return intents
