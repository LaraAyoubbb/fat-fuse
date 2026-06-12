#include "big_brother.h"
#include "fat_fuse_ops.h"
#include "fat_table.h"
#include "fat_util.h"
#include "fat_volume.h"
#include <stdio.h>
#include <string.h>

int bb_is_log_file_dentry(fat_dir_entry dir_entry) {
  return strncmp(LOG_FILE_BASENAME, (char *)(dir_entry->base_name), 2) == 0 &&
         strncmp(LOG_FILE_EXTENSION, (char *)(dir_entry->extension), 3) == 0;
}

int bb_is_log_filepath(char *filepath) {
  return strcmp(filepath, "fs.log") == 0;
}

int bb_is_log_dirpath(char *filepath) { return strcmp(filepath, "bb") == 0; }

// devuelve 0 si hubo un error. sino, devuelve el cluster en donde fue creado el
// directorio huerfano.
int bb_create_orphan_directory(fat_volume vol) {
  // 1. Buscar un cluster libre
  u32 free_cluster = fat_table_get_next_free_cluster(vol->table);
  if (free_cluster == FAT_CLUSTER_END_OF_CHAIN_MAX) {
    printf("No hay clusters libres disponibles.\n");
    return 0;
  }

  // 2. Marcar el cluster como BAD_SECTOR
  if (fat_table_set_next_cluster(vol->table, free_cluster,
                                 FAT_CLUSTER_BAD_SECTOR) != 0) {
    printf("Error al marcar el cluster %u como BAD_SECTOR.\n", free_cluster);
    return 0;
  }

  // 3. Crear el directorio huérfano "/bb"
  fat_file bb_dir =
      fat_file_init_orphan_dir(strdup(BB_DIRNAME), vol->table, free_cluster);
  bb_dir->start_cluster = free_cluster;
  fat_tree_insert(vol->file_tree, NULL, bb_dir);

  printf("Directorio huérfano '%s' creado con cluster %u (BAD_SECTOR).\n",
         BB_DIRNAME, free_cluster);

  // 4. Crear el archivo oculto "/bb/fs.log"
  fat_file log_file = fat_file_init(vol->table, false, strdup(BB_LOG_FILE));
  fat_file_dentry_add_child(bb_dir, log_file);

  printf("[BBFS] Archivo oculto '%s' creado dentro de '%s'.\n", BB_LOG_FILE,
         BB_DIRNAME);

  // 5. Recargar hijos de /bb para que aparezca en el árbol
  fat_tree_node bb_node =
      fat_tree_node_search(vol->file_tree, strdup(BB_DIRNAME));
  if (bb_node != NULL) {
    fat_fuse_load_directory_children(vol, bb_node);
  } else {
    printf("Advertencia: no se encontró el nodo '%s' en el árbol.\n",
           BB_DIRNAME);
  }

  return free_cluster;
}

// devuelve 0 si no se encontró el cluster huérfano. si se encuentra, devuelve
// el respectivo cluster
u32 bb_find_orphan_cluster(fat_volume vol) {
  size_t bytes_per_cluster = fat_table_bytes_per_cluster(vol->table);
  void *buf = malloc(bytes_per_cluster);

  if (!buf)
    return 0;

  for (u32 cluster = 2; cluster < MAX_CLUSTERS; cluster++) {
    u32 next = fat_table_get_next_cluster(vol->table, cluster);
    off_t offset = fat_table_cluster_offset(vol->table, cluster);

    size_t bytes = full_pread(vol->table->fd, buf, bytes_per_cluster, offset);

    if (!fat_table_cluster_is_bad_sector(
            le32_to_cpu(((const le32 *)vol->table->fat_map)[cluster])) ||
        !fat_table_cluster_is_EOC(next) || (bytes == 0))
      continue;

    fat_dir_entry entry = (fat_dir_entry)buf;

    // Buscar el directorio huérfano por nombre
    if (bb_is_log_file_dentry(entry)) {
      DEBUG("%s %s", entry->base_name, entry->extension);
      free(buf);
      return cluster;
    }
  }

  free(buf);
  return 0;
}

/*

//true si el cluster tiene fs.log como primera entrada. false en cualquier otro
caso bool bb_verify_orphan_directory(fat_volume vol, u32 cluster) {
    // Crear un directorio temporal apuntando al cluster a verificar
    fat_file tmp_dir = fat_file_init_orphan_dir(".bb_orphan", vol->table,
cluster); if (tmp_dir == NULL) { return false;
    }

    // Leer las entradas del cluster
    GList *children = fat_file_read_children(tmp_dir);
    if (children == NULL) {
        fat_file_destroy(tmp_dir);
        return false;
    }

    // Buscar si entre los hijos existe "fs.log"
    bool found = false;
    for (GList *node = children; node != NULL; node = node->next) {
        fat_file child = node->data;

        if (child != NULL && bb_is_log_file_dentry(child->dentry)) {
            found = true;
            break;
        }
    }

    // Liberar memoria
    g_list_free_full(children, (GDestroyNotify)fat_file_destroy);
    fat_file_destroy(tmp_dir);

    // Devolver true si encontramos fs.log
    return found;
}

*/