"""Immutable category mapping for the Grove Vision AI V2 deployment model."""

CLASS_NAMES = ["pedestrian", "vehicle", "trashbin", "stairs", "pole"]

ROD_TO_FIVE_CLASS = {
    2: 1,   # Car -> vehicle
    3: 0,   # Person -> pedestrian
    4: 3,   # Stairs -> stairs
    6: 4,   # Electrical Pole -> pole
    9: 2,   # Dustbin -> trashbin
    15: 1,  # Truck -> vehicle
    16: 1,  # Bus -> vehicle
}


def remap_category(rod_category_id: int) -> int | None:
    """Map one ROD category id to the deployment id, or discard it."""
    return ROD_TO_FIVE_CLASS.get(rod_category_id)
